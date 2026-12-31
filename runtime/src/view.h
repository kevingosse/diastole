// One dia_view: the message loop's tasks, the timers, the streams and the way in for the agent's tools, around the core.
//
// Everything here is the same on every system. What touches windows, browsers and clocks is added by a class for each of
// them: win/win_view.h and mac/mac_view.h.
#pragma once

#include <atomic>
#include <deque>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <shared_mutex>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include "announcement.h"
#include "core.h"
#include "line_server.h"
#include "view_surface.h"

namespace dia {

class View : public std::enable_shared_from_this<View>, protected CoreHost, protected ViewSurface::Site {
 public:
  struct Config {
    std::string app_id;
    std::shared_ptr<Desk> desk;  // made from the app's contract
    std::string builtin_ui;
    std::filesystem::path data_folder;
    void* parent = nullptr;  // an HWND or an NSView*
    uint32_t background = 0;
    bool allow_push = false, fresh = false;
    bool use_engine = false;  // for every UI that brings a part for it. The others get a web view.
    bool may_choose = false;  // the engine is fine, too, if web views can't work here
    std::function<void(const Event&)> on_event;
  };

  // Each system has its own version of these two. The first says whether a view can live in there, in this thread, or why
  // not. The other one returns null, with a reason, if it can't work. The first UI loads once the message loop runs.
  static bool check_parent(void* parent, std::string& error);
  static std::shared_ptr<View> open(Config config, std::string& error);

  virtual ~View() = default;  // each system's version calls close()
  View(const View&) = delete;
  View& operator=(const View&) = delete;

  // Ends everything. Safe inside an event handler. The object stays until the last pointer to it is gone.
  void close();

  // The opening thread only.
  bool is_own_thread() const { return std::this_thread::get_id() == thread_; }
  void set_bounds(const Bounds& bounds);
  void set_visible(bool visible);
  void focus();
  void load(std::string path);
  bool rollback();
  void reset();

  // Any thread.
  bool set(std::string_view path, std::string_view json, std::string& error);
  bool splice(std::string_view path, size_t index, size_t remove, std::string_view json_array, std::string& error);
  bool set_stream(std::string_view name, const float* values, size_t count, std::string& error);
  bool reply(uint64_t call_id, std::string_view json, std::string& error);
  bool fail(uint64_t call_id, std::string_view message, std::string& error);

  // Held during every call from the app. Events never arrive inside one, even if the system runs messages meanwhile.
  class AppCall {
   public:
    explicit AppCall(View& view) : view_(view) { ++view_.app_calls_; }
    ~AppCall() {
      if (--view_.app_calls_ == 0 && view_.tasks_waited_) view_.tasks_can_run();
    }
    AppCall(const AppCall&) = delete;
    AppCall& operator=(const AppCall&) = delete;

   private:
    View& view_;
  };

 protected:
  explicit View(Config config);
  // The last step of open(), when everything of the system's part is ready.
  void begin();

  // ---- what each system adds ----

  // Any thread: the message loop has to call run_tasks() soon. Keeping the view alive meanwhile is up to the caller.
  virtual void wake_loop() = 0;
  // time_is_up() has to be called after that long, from any thread. kNever: not at all. Only the last call counts.
  virtual void start_timer(double ms) = 0;
  // The first UI will need a web view. Whatever takes a while can begin now.
  virtual void prepare_browser() = 0;
  virtual std::string browser_problem() { return {}; }  // why there can't be any web views
  // The container holds all surfaces and shows the background colour. `bounds` may be empty, or less than that.
  virtual void place_container(const Bounds& bounds) = 0;
  virtual void show_container(bool visible) = 0;
  virtual std::string window_title() = 0;
  // The core is gone, and with it all surfaces. Now everything else goes. Nothing may call back afterwards.
  virtual void end_platform() = 0;

  // ---- and what it calls ----

  void run_tasks();
  void time_is_up() { post([this] { on_timer(); }); }  // any thread

  // A page without a size would count as blank. While there is no room for it, it keeps what it had.
  Size page_size() const;
  ViewSurface* surface() const { return static_cast<ViewSurface*>(core_->surface()); }
  const std::vector<ViewSurface*>& surfaces() const { return surfaces_; }
  const char* backend() const;

  // Every value that the app writes into a stream goes there, too, until this is called with null.
  void share_streams(float* memory);
  const std::string& stream_layout() const { return config_.desk->stream_layout(); }

  // ViewSurface::Site
  void post(std::function<void()> task) override;  // any thread
  void rescue_key_pressed() override;
  void surface_added(ViewSurface& surface) override;
  void surface_removed(ViewSurface& surface) override;

  // The rest of CoreHost is up to the system.
  std::vector<float> stream_values() override;
  void call_after(double ms, std::function<void()> task) override;
  void show(Surface& next, Surface* previous) override;
  void set_alarm(double when) override;
  void emit(Event event) override;
  void answer(uint64_t client, std::string line) override;

  Config config_;
  bool closed_ = false;  // changed by the opening thread only
  Bounds bounds_;        // the last ones with room for a page
  std::unique_ptr<Core> core_;

 private:
  void open_control();
  void tasks_can_run();
  void on_timer();
  void set_timer();
  void data_changed();  // any thread
  void flush();

  const std::thread::id thread_ = std::this_thread::get_id();
  // Other threads hold this while they use the view. close() waits for them, they never wait for anything.
  std::shared_mutex life_;
  bool wants_focus_ = false;  // the app asked for it before there was a UI

  std::mutex tasks_mutex_;
  std::deque<std::function<void()>> tasks_;
  bool woken_up_ = false;
  int app_calls_ = 0;
  bool tasks_waited_ = false;

  double alarm_ = kNever;
  struct Timer {
    double when;
    std::function<void()> task;
  };
  std::vector<Timer> timers_;

  std::atomic<bool> flush_pending_{false};
  double burst_began_ = 0;
  int burst_ = 0;

  std::mutex stream_mutex_;
  std::vector<ViewSurface*> surfaces_;  // changed by the opening thread only, and only under this lock
  std::vector<float> stream_values_;
  float* shared_streams_ = nullptr;

  std::unique_ptr<LineServer> server_;
  std::unique_ptr<Announcement> announcement_;
};

}  // namespace dia
