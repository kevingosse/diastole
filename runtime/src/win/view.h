// One dia_view: the windows, the browser, the message loop and the control pipe around a session.
#pragma once

#include "util.h"
#include "web_page.h"
#include "web_surface.h"
#include "win_surface.h"

#include <atomic>
#include <deque>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <shared_mutex>
#include <string>
#include <utility>
#include <vector>

#include "../core/contract.h"
#include "../core/control.h"
#include "../core/library.h"
#include "../core/session.h"
#include "../core/store.h"
#include "announcement.h"
#include "pipe_server.h"

namespace dia::win {

class View final : public std::enable_shared_from_this<View>, SessionHost, ControlHost, WebSurface::Site {
 public:
  struct Config {
    std::string app_id;
    std::shared_ptr<const Contract> contract;
    std::string builtin_ui;
    std::filesystem::path data_folder;
    HWND parent = nullptr;
    uint32_t background = 0;
    bool allow_push = false, check_data = false, fresh = false;
    bool use_engine = false;  // for every UI that brings a part for it. The others get a web view.
    std::function<void(const Event&)> on_event;
  };

  // Null, with a reason, if it can't work. The first UI loads once the message loop runs.
  static std::shared_ptr<View> open(Config config, std::string& error);
  ~View();

  // Ends everything. Safe inside an event handler. The object stays until the last pointer to it is gone.
  void close();

  // The opening thread only.
  void set_bounds(const RECT& bounds);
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

  DWORD thread() const { return thread_; }

  // Held during every call from the app. Events never arrive inside one, even if Windows runs messages meanwhile.
  class AppCall {
   public:
    explicit AppCall(View& view) : view_(view) { ++view_.app_calls_; }
    ~AppCall() {
      if (--view_.app_calls_ == 0 && view_.tasks_waited_) view_.wake_up();
    }
    AppCall(const AppCall&) = delete;
    AppCall& operator=(const AppCall&) = delete;

   private:
    View& view_;
  };

 private:
  explicit View(Config config);
  bool create_windows(std::string& error);
  void open_control();

  static LRESULT CALLBACK container_window(HWND window, UINT message, WPARAM w, LPARAM l);
  static LRESULT CALLBACK message_window(HWND window, UINT message, WPARAM w, LPARAM l);
  static LRESULT CALLBACK message_hook(int code, WPARAM taken, LPARAM message);
  static void CALLBACK move_hook(HWINEVENTHOOK, DWORD event, HWND window, LONG object, LONG child, DWORD thread, DWORD time);

  // SessionHost
  std::unique_ptr<Surface> create_surface(std::shared_ptr<const Package> package, SurfaceClient& client) override;
  double start_limit() override { return start_limit_; }
  void end_browser() override;
  bool give_up_engine() override { return std::exchange(config_.use_engine, false); }
  void show(Surface& next, Surface* previous) override;
  double now() override;
  void set_alarm(double when) override;
  void emit(Event event) override;

  // ControlHost
  Window window() override;
  Usage usage() override;
  std::vector<float> stream_values() override;
  void call_after(double ms, std::function<void()> task) override;

  // WebSurface::Site
  void post(std::function<void()> task) override;  // any thread
  ICoreWebView2SharedBuffer* stream_buffer() override;
  const std::string& stream_layout() const override { return stream_layout_; }
  void rescue_key_pressed() override;
  void surface_added(WinSurface& surface) override;
  void surface_removed(WinSurface& surface) override;

  void wake_up();
  void run_tasks();
  static void CALLBACK time_is_up(PTP_CALLBACK_INSTANCE, void* view, PTP_TIMER);
  void on_timer();
  void set_timer();
  void data_changed();  // any thread
  void flush();
  void drop_stream_buffer();
  void start_browser();
  void resize_surfaces();
  SIZE page_size() const;

  Config config_;
  const DWORD thread_ = GetCurrentThreadId();
  bool owns_com_ = false;

  // Other threads hold this while they use the view. close() waits for them, they never wait for anything.
  std::shared_mutex life_;
  bool closed_ = false;  // changed by the opening thread only

  HWND container_ = nullptr;  // inside the app's window: holds the surfaces, shows the background colour
  HWND messages_ = nullptr;   // never visible: brings work back to this thread
  RECT bounds_{};
  bool wants_focus_ = false;  // the app asked for it before there was a UI
  bool moved_ = false;        // the pages are about to hear that a window around them moved

  // Both are null as long as no UI needs a browser.
  std::shared_ptr<BrowserFolder> browser_folder_;
  std::shared_ptr<WebEnvironment> environment_;
  double start_limit_ = 0;

  std::mutex tasks_mutex_;
  std::deque<std::function<void()>> tasks_;
  bool woken_up_ = false;
  int app_calls_ = 0;
  bool tasks_waited_ = false;

  PTP_TIMER timer_ = nullptr;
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
  std::vector<WinSurface*> surfaces_;  // changed by the opening thread only, and only under this lock
  std::vector<float> stream_values_;
  std::string stream_layout_;
  ComPtr<ICoreWebView2SharedBuffer> stream_buffer_;
  float* stream_memory_ = nullptr;

  DataStore store_;
  std::unique_ptr<Library> library_;
  std::unique_ptr<Session> session_;
  std::unique_ptr<Control> control_;
  std::unique_ptr<PipeServer> pipe_;
  std::unique_ptr<Announcement> announcement_;
};

}  // namespace dia::win
