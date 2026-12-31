// What a view needs from Windows: windows, a clock, WebView2 and keyboard hooks.
#pragma once

#include "util.h"
#include "web_page.h"
#include "web_surface.h"

#include <memory>
#include <string>

#include "../view.h"

namespace dia::win {

class WinView final : public View, WebSurface::Streams {
 public:
  explicit WinView(Config config) : View(std::move(config)) {}
  ~WinView() override;
  bool open(std::string& error);

 private:
  HWND parent() const { return static_cast<HWND>(config_.parent); }
  bool create_windows(std::string& error);

  static LRESULT CALLBACK container_window(HWND window, UINT message, WPARAM w, LPARAM l);
  static LRESULT CALLBACK message_window(HWND window, UINT message, WPARAM w, LPARAM l);
  static LRESULT CALLBACK message_hook(int code, WPARAM taken, LPARAM message);
  static void CALLBACK move_hook(HWINEVENTHOOK, DWORD event, HWND window, LONG object, LONG child, DWORD thread, DWORD time);
  static void CALLBACK timer_callback(PTP_CALLBACK_INSTANCE, void* view, PTP_TIMER) { static_cast<WinView*>(view)->time_is_up(); }

  // View
  void wake_loop() override;
  void start_timer(double ms) override;
  void prepare_browser() override { start_browser(); }
  std::string browser_problem() override { return WebEnvironment::problem(); }
  void place_container(const Bounds& bounds) override;
  void show_container(bool visible) override { ShowWindow(container_, visible ? SW_SHOWNA : SW_HIDE); }
  std::string window_title() override;
  void end_platform() override;

  // CoreHost
  std::unique_ptr<Surface> create_surface(std::shared_ptr<const Package> package, bool engine, SurfaceClient& client) override;
  double start_limit() override { return start_limit_; }
  void end_browser() override;
  double now() override;
  Window window() override;
  Usage usage() override;

  // WebSurface::Streams
  ICoreWebView2SharedBuffer* buffer() override;
  const std::string& layout() const override { return stream_layout(); }

  void start_browser();
  void drop_stream_buffer();

  bool owns_com_ = false;
  HWND container_ = nullptr;  // inside the app's window: holds the surfaces, shows the background colour
  HWND messages_ = nullptr;   // never visible: brings work back to this thread
  PTP_TIMER timer_ = nullptr;
  bool moved_ = false;        // the pages are about to hear that a window around them moved

  // Both are null as long as no UI needs a browser.
  std::shared_ptr<BrowserFolder> browser_folder_;
  std::shared_ptr<WebEnvironment> environment_;
  double start_limit_ = 0;
  ComPtr<ICoreWebView2SharedBuffer> stream_buffer_;
};

}  // namespace dia::win
