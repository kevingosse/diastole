// The heart of the runtime, as the C++ around it sees it. It's written in Blood (runtime/core) and lives in a library of its
// own, diastole_core.dll. It decides everything; what touches the system is up to CoreHost and Surface.
//
// If something goes wrong inside the core, the app goes on: the UIs start again, and the app's data are still there.
#pragma once

#include <cstdint>
#include <deque>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

#include "core/package.h"
#include "core/surface.h"

namespace dia {

// The app's data and the commands that wait for its answer. Any thread may use it.
class Desk {
 public:
  // Null, with a reason, if the JSON isn't a contract. `check`: compare everything the app says with the contract.
  static std::shared_ptr<Desk> open(std::string_view contract, bool check, std::string& error);
  ~Desk();
  Desk(const Desk&) = delete;
  Desk& operator=(const Desk&) = delete;

  // Return false, with a reason, if the path or the value is wrong. `changed` says whether there is anything new to send.
  bool set(std::string_view path, std::string_view json, bool& changed, std::string& error);
  bool splice(std::string_view path, size_t index, size_t remove, std::string_view json_array, bool& changed, std::string& error);
  // The app's answer to a command: a value, or why it failed. False, with a reason, if nobody waits under this id, or if it
  // isn't what the contract promises. Core::flush_answers() sends the answers.
  bool reply(uint64_t call_id, std::string_view json, std::string& error);
  bool fail(uint64_t call_id, std::string_view message, std::string& error);

  struct Stream {
    std::string name;
    size_t length = 0;
    size_t offset = 0;  // all streams live in one block, one after the other
  };
  const std::vector<Stream>& streams() const { return streams_; }
  const Stream* find_stream(std::string_view name) const;
  size_t stream_floats() const { return stream_floats_; }
  const std::string& stream_layout() const { return stream_layout_; }  // {"streams": {name: [offset, length]}}

 private:
  friend class Core;
  Desk() = default;
  bool change(std::string_view path, std::string_view json, uint64_t index, int64_t remove, bool& changed, std::string& error);

  uint64_t handle_ = 0;
  // Only one thread at a time may use the desk. While the session works, that's the one it runs on.
  std::mutex mutex_;
  std::vector<Stream> streams_;
  size_t stream_floats_ = 0;
  std::string stream_layout_;
};

enum class EventType : uint32_t { kCall = 1, kSwapped = 2, kRejected = 3, kRolledBack = 4, kLog = 5 };

struct Event {
  EventType type;
  uint64_t call_id = 0;
  std::string name;
  std::string json;
};

constexpr double kNever = std::numeric_limits<double>::infinity();

// The platform around a core.
class CoreHost {
 public:
  // Starts a UI that nobody sees yet, in a process or script engine of its own. `engine`: Diastole's own engine may draw it.
  virtual std::unique_ptr<Surface> create_surface(std::shared_ptr<const Package> package, bool engine, SurfaceClient& client) = 0;
  // How long the surface that was just created may take until its UI starts loading, in ms. The very first one may have
  // to wait for a browser.
  virtual double start_limit() = 0;
  // The browser hangs. End it. No surface in it works after that, but new ones do.
  virtual void end_browser() = 0;
  // Puts `next` in front of `previous` (null at the start) in one step: no frame may show neither of them. If
  // `previous` has the keyboard focus, it moves along. `previous` stays untouched behind `next`.
  virtual void show(Surface& next, Surface* previous) = 0;
  // Milliseconds on a clock that only runs while the PC is awake.
  virtual double now() = 0;
  // Call Core::tick() at that time. There is only one alarm; kNever switches it off.
  virtual void set_alarm(double when) = 0;
  // Passes an event to the app, later, from the message loop.
  virtual void emit(Event event) = 0;
  // For a client of the control pipe: one line, without the line break.
  virtual void answer(uint64_t client, std::string line) = 0;

  // ---- what the tools want to know ----

  struct Window {
    double width = 0, height = 0;  // CSS pixels
    double scale = 1;
    const char* backend = "web";  // what draws the UI on screen: "web" or "engine"
  };
  virtual Window window() = 0;
  // Of the app and everything that draws its UI.
  struct Usage {
    double cpu_ms = 0;     // since the start
    double memory_mb = 0;  // private memory in RAM
    bool asleep = false;   // the screens are off or the computer is locked, so the system takes hardly any frames
  };
  virtual Usage usage() = 0;
  // The current values of all streams, in the contract's order.
  virtual std::vector<float> stream_values() = 0;
  virtual void call_after(double ms, std::function<void()> task) = 0;

 protected:
  ~CoreHost() = default;
};

// Which UI is on screen, how a new one replaces it, and how the old one comes back. Use it from one thread.
class Core {
 public:
  struct Config {
    std::string data_folder;  // where pushed packages are kept
    std::string builtin_ui;   // path of the package that comes with the app
    std::string app_id;
    bool fresh = false;       // begin with the built-in UI, whatever was on screen last time
    bool use_engine = false;  // for every UI that brings a part for it
  };

  Core(CoreHost& host, std::shared_ptr<Desk> desk, Config config);
  ~Core();  // and with it all surfaces
  Core(const Core&) = delete;
  Core& operator=(const Core&) = delete;

  // Brings up the first UI.
  void launch();
  // Replaces the UI with the package at `path`.
  void push(std::string_view path);
  // Back to the UI before this one. Returns false if there is none.
  bool rollback(std::string_view why);
  // Back to the UI that comes with the app.
  void reset(std::string_view why);
  // The reserved key: back once, or to the built-in UI if it's pressed twice.
  void rescue();
  // The app is closing. If the UI was fine, it will be there next time.
  void close();

  void set_visible(bool visible);
  // Sends what changed on the desk, and the answers to commands.
  void flush();
  void flush_answers();
  // The alarm went off.
  void tick();
  // A remark by the platform, for the log.
  void warn(std::string_view text);
  // A request from a client of the control pipe: one JSON object. CoreHost::answer() gets the answer, at once or later.
  void control(uint64_t client, std::string_view line);

  // The surface on screen, null before the first one.
  Surface* surface() const;

  void break_for_tests();

 private:
  // One UI, as long as it has a surface.
  struct Ui final : SurfaceClient {
    Core& core;
    const uint64_t number;
    std::shared_ptr<const Package> package;
    std::unique_ptr<Surface> surface;

    Ui(Core& c, uint64_t n) : core(c), number(n) {}
    void surface_loading() override;
    void surface_message(std::string text) override;
    void surface_lost(Loss loss, std::string why) override;
  };
  // Something the core wants done, see Do in runtime/core/core/session.blood.
  struct Effect {
    uint32_t what;
    bool flag;
    uint64_t ui, number;
    double value;
    std::string text, more;
  };

  void begin(bool fresh);
  template <class F>
  uint32_t enter(F&& call);
  void carry_out(Effect& effect);
  void start_again(const std::string& why);
  void ask_usage(uint64_t number);
  Ui* find(uint64_t number) const;

  CoreHost& host_;
  const std::shared_ptr<Desk> desk_;
  Config config_;
  uint64_t handle_ = 0;
  uint64_t run_ = 0;  // which session this is. Answers for an earlier one don't count.
  int crashes_ = 0;
  double last_crash_ = -kNever;

  std::map<uint64_t, std::unique_ptr<Ui>> uis_;
  uint64_t on_screen_ = 0;
  std::unique_lock<std::mutex> lock_;  // held while the session works, except when it waits for a disk
  std::deque<Effect> effects_;
  bool working_ = false;
};

}  // namespace dia
