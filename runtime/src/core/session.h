// The heart of the runtime: which UI is on screen, how a new one replaces it, and how the old one comes back.
//
// Session is a state machine. It never waits and has no thread: events come in through its methods, and one alarm
// covers every time limit. It knows surfaces only through surface.h, so it works for any platform and for tests.
// Use it from one thread. Only the DataStore may be touched from others.
#pragma once

#include <cstdint>
#include <deque>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "contract.h"
#include "flood.h"
#include "json.h"
#include "library.h"
#include "package.h"
#include "store.h"
#include "surface.h"

namespace dia {

enum class EventType : uint32_t { kCall = 1, kSwapped = 2, kRejected = 3, kRolledBack = 4, kLog = 5 };

struct Event {
  EventType type;
  uint64_t call_id = 0;
  std::string name;
  std::string json;
};

// The platform around a session.
class SessionHost {
 public:
  // Starts a UI that nobody sees yet. It must get a process or script engine of its own.
  virtual std::unique_ptr<Surface> create_surface(std::shared_ptr<const Package> package, SurfaceClient& client) = 0;
  // How long the surface that was just created may take until its UI starts loading, in ms. The very first one may have
  // to wait for a browser.
  virtual double start_limit() = 0;
  // The browser hangs. End it. No surface in it works after that, but new ones do.
  virtual void end_browser() = 0;
  // Our own engine can't draw on this PC. Create every surface in a browser from now on. False: that's what it did anyway.
  virtual bool give_up_engine() = 0;
  // Puts `next` in front of `previous` (null at the start) in one step: no frame may show neither of them. If
  // `previous` has the keyboard focus, it moves along. `previous` stays untouched behind `next`.
  virtual void show(Surface& next, Surface* previous) = 0;
  // Milliseconds on a clock that only runs while the PC is awake.
  virtual double now() = 0;
  // Call Session::tick() at that time. There is only one alarm; kNever switches it off.
  virtual void set_alarm(double when) = 0;
  // Passes an event to the app, later, from the message loop.
  virtual void emit(Event event) = 0;

 protected:
  ~SessionHost() = default;
};

constexpr double kNever = std::numeric_limits<double>::infinity();

// A time limit for somebody else's answer.
struct Deadline {
  double at = kNever, ms = 0;
  bool extended = false;

  void start(double now, double limit) {
    at = now + limit;
    ms = limit;
    extended = false;
  }
  // If one looks much too late, the app's own thread was busy, and the answer may be waiting right behind this call. So
  // nobody is blamed, and the time starts again. Once: a UI can keep that thread busy, too.
  bool over(double now) {
    if (now < at) return false;
    if (extended || now - at <= ms / 5) return true;
    at = now + ms;
    extended = true;
    return false;
  }
};

// How a request to change the UI ended.
struct Outcome {
  bool swapped = false;
  std::string reason;   // why it was refused, or why the UI went back
  std::string package;  // id of the UI on screen now
  double ms = 0;
  bool state_reset = false;  // there was an old view state, but the new UI started without it
  Json log = Json::array();  // what the new UI logged while starting
};

class Session {
 public:
  using Done = std::function<void(const Outcome&)>;

  struct Config {
    std::shared_ptr<const Contract> contract;
    std::string builtin_ui;  // path of the package that comes with the app
    bool fresh = false;      // begin with it, whatever was on screen last time
    bool check_data = false;  // compare the app's answers with the contract
  };

  Session(SessionHost& host, DataStore& store, Library& library, Config config);
  ~Session();

  // Brings up the first UI.
  void launch();
  // Replaces the UI with the package at `path`.
  void push(std::string path, Done done = nullptr);
  // Back to the UI before this one. Returns false if there is none.
  bool rollback(std::string why, Done done = nullptr);
  // Back to the UI that comes with the app.
  void reset(std::string why, Done done = nullptr);
  // The reserved key: back once, or to the built-in UI if it's pressed twice.
  void rescue();
  // The app is closing. If the UI was fine, it will be there next time.
  void close();

  void set_visible(bool visible);
  // Sends what changed in the store.
  void flush();
  // The alarm went off.
  void tick();

  // Any thread. The app's answer to a command: a value, or why it failed. Returns false, with a reason, if nobody
  // waits under this id, or if it isn't what the contract promises. flush_answers() sends the answers.
  bool reply(uint64_t call_id, const Json& value, std::string& error);
  bool fail(uint64_t call_id, std::string_view message, std::string& error);
  void flush_answers();

  // Questions to the UI on screen. They always get an answer: an error if there is no UI, if it's stuck, or if it's
  // replaced meanwhile. Pictures and measurements work while the view is hidden, too.
  void ask_state(std::function<void(std::string json, std::string error)> done);
  void capture(const std::string& path, std::function<void(std::string error)> done);
  void measure(double ms, std::function<void(std::vector<double> frames, std::string error)> done);

  // A remark by the platform, for the log.
  void warn(std::string text);

  // The surface on screen, null before the first one.
  Surface* surface() const { return live_ ? live_->surface.get() : nullptr; }
  // The package on screen, and the file it's in.
  std::shared_ptr<const Package> package() const { return live_ ? live_->package : nullptr; }
  std::string package_file() const;

  // "current" and "history" for the tools.
  Json describe() const;

  // Everything that was logged lately, numbered.
  struct LogLine {
    uint64_t number;
    std::string level, text, package;  // package is empty for the runtime's own messages
  };
  const std::deque<LogLine>& log() const { return log_; }

 private:
  // One UI, from the first try to load it until it's gone.
  struct Instance final : SurfaceClient {
    enum class Phase {
      kCreating,  // the surface is being set up
      kLoading,   // waiting for hello
      kAsking,    // waiting for the old UI's state
      kMounting,  // waiting for mounted
      kPainting,  // waiting for its first frame, or the first one after it slept
      kLive,      // on screen
      kLeaving,   // just covered by another one
      kStandby,   // asleep, ready to come back
    };

    Session& session;
    std::shared_ptr<const Package> package;
    bool builtin = false;
    uint64_t serial = 0;
    std::unique_ptr<Surface> surface;
    Phase phase = Phase::kCreating;

    std::string state = "null";  // the last view state we know of: at first the one it started with
    bool awake = true;
    bool synced = false;         // gets every data change
    uint64_t version = 0;        // of the data it knows
    std::vector<Event> held;     // commands it called before it was on screen
    size_t open_calls = 0;       // commands that wait for the app's answer
    std::string load_error;
    double began = kNever;       // when its script could start

    bool ping_open = false;
    int missed = 0;
    uint32_t ping = 0;

    FloodMeter meter;

    Instance(Session& s, std::shared_ptr<const Package> p, bool b);
    std::string key() const { return builtin ? std::string() : package->id(); }
    void surface_loading() override;
    void surface_message(std::string text) override;
    void surface_lost(Loss loss, std::string why) override;
  };
  using Phase = Instance::Phase;
  using Owned = std::unique_ptr<Instance>;

  struct Job {
    enum class Kind { kLaunch, kPush, kBack, kReset, kRestart };
    Kind kind;
    std::string path;  // kPush
    std::string why;   // kBack and kReset
    Done done;
    bool without_state = false;  // the UI failed with the old view state already
  };

  struct Swap {
    Job job;
    double began = 0;
    std::shared_ptr<const Package> package;
    bool builtin = false;
    bool woken = false;        // the old UI was still there
    std::string state = "null";
    bool ask_live = false;     // the state comes from the UI on screen
    bool state_reset = false;
    Json log = Json::array();
    Owned next;
    Deadline deadline;
  };

  // Every way into the session holds one of these. When the outermost ends, the session tidies up: finished UIs are
  // deleted, the next job begins, the alarm is set. Until then nothing that is still in use goes away.
  class Turn {
   public:
    explicit Turn(Session& s) : s_(s) { ++s_.turns_; }
    ~Turn() {
      if (--s_.turns_ == 0) s_.end_turn();
    }
    Turn(const Turn&) = delete;
    Turn& operator=(const Turn&) = delete;

   private:
    Session& s_;
  };

  void end_turn();
  void begin(Job job);
  void create_next();
  void bring_back(Owned old);
  void start_next(std::string state);
  void next_is_late();
  void next_failed(const std::string& why);
  void live_failed(const std::string& why);
  void failed(Instance& who, const std::string& why);
  void refuse(Swap swap, const std::string& why);
  void abandon(const std::string& why);
  void start_over(const std::string& why, bool hangs);
  double pause_before_retry();
  void try_again(Swap over, const std::string& why, double pause);
  void stop(Instance& who);
  void present();
  void settle();
  void trash(Owned& instance);

  void on_loading(Instance& who);
  void on_message(Instance& who, std::string text);
  void on_lost(Instance& who, Loss loss, const std::string& why);
  void on_call(Instance& who, const Json& message);
  void on_state(Instance& who, const Json& message);
  void release_held(Instance& who);

  // Dead, because its browser ended.
  bool is_gone(const Instance& who) const { return who.serial <= lost_serial_ && who.surface->in_browser(); }
  bool live_runs() const { return live_ && !live_failed_ && !is_gone(*live_); }
  void watch_live();
  void ask_browser(Instance& through);
  double trouble_since() const;
  bool browser_hangs() const { return trouble_since() != kNever; }
  void sleep(Instance& who);
  void wake(Instance& who);
  uint64_t expect(double ms, bool needs_frames, std::function<void(std::string error)> fail);
  bool fulfil(uint64_t number);
  void send_changes(const std::string& changes, uint64_t version);
  void write_log(const char* level, std::string text, const Instance* from = nullptr);

  SessionHost& host_;
  DataStore& store_;
  Library& library_;
  const Config config_;

  std::deque<Job> jobs_;
  std::optional<Swap> swap_;
  Owned live_, leaving_, standby_;
  std::vector<Owned> trash_;
  int turns_ = 0;

  bool closed_ = false;
  bool visible_ = true;
  bool live_failed_ = false;
  std::string live_failure_;
  bool keep_leaving_ = false;
  int builtin_failures_ = 0;
  int retries_ = 0;
  double last_retry_ = -kNever;
  // Waits for its next chance while nothing is on screen. Any other UI that makes it there puts an end to this.
  std::optional<Job> retry_;
  double retry_at_ = kNever;
  uint64_t lost_serial_ = 0;  // every UI up to this one that was in a browser went away with it

  double asked_at_ = kNever;  // the browser was asked something then, and hasn't answered yet
  uint64_t asked_through_ = 0;
  double slow_since_ = kNever, slow_until_ = -kNever;  // it took long for an answer lately
  // A UI went away, and the browser hasn't answered since. If it hangs now, that may be because of work the UI left behind.
  bool leftovers_ = false;
  bool was_behind_ = false;  // the last tick for the UI on screen came late
  double last_rescue_ = -kNever;
  uint64_t serial_ = 0;

  double leaving_until_ = kNever, standby_until_ = kNever, good_at_ = kNever, next_ping_ = kNever;

  std::map<std::string, std::string> states_;  // the last view state of UIs one can go back to

  // What the UI on screen was asked for and hasn't delivered yet.
  struct Request {
    uint64_t number;
    uint64_t instance;
    Deadline deadline;
    bool needs_frames;
    std::function<void(std::string error)> fail;
  };
  std::vector<Request> requests_;
  uint64_t request_number_ = 0;
  struct StateRequest {
    uint64_t number;
    std::function<void(std::string json, std::string error)> done;
  };
  std::vector<StateRequest> state_requests_;

  // Commands that wait for an answer. The app may answer from any thread.
  struct Call {
    uint64_t instance;
    Json id;  // the UI's own number for it
    const Contract::Command* command;
  };
  std::mutex calls_mutex_;
  std::map<uint64_t, Call> calls_;
  struct Answer {
    Call call;
    std::string message;
  };
  std::vector<Answer> answers_;
  bool answer(uint64_t call_id, const Json* value, std::string_view message, std::string& error);
  uint64_t next_call_ = 0;

  std::deque<LogLine> log_;
  uint64_t log_number_ = 0;
};

}  // namespace dia
