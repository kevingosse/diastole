// A Surface drawn by WebView2, in a window of its own.
#pragma once

#include "util.h"
#include "web_page.h"
#include "win_surface.h"

#include <functional>
#include <memory>
#include <string>

namespace dia::win {

// Ctrl+Shift+F12, for the message that is being handled right now.
bool is_rescue_key(UINT virtual_key);

class WebSurface final : public WinSurface, WebPageClient {
 public:
  class Site : public WinSurface::Site {
   public:
    // The memory with all streams and the description of it. Null if there are none.
    virtual ICoreWebView2SharedBuffer* stream_buffer() = 0;
    virtual const std::string& stream_layout() const = 0;

   protected:
    ~Site() = default;
  };

  static void register_window_class();

  // Stays out of view, left of the container's visible area, until raise().
  WebSurface(Site& site, HWND container, SIZE size, uint32_t background, std::shared_ptr<WebEnvironment> environment,
             std::shared_ptr<const Package> package, SurfaceClient& client);
  ~WebSurface() override;

  void stop() override { page_->end(); }
  void send(std::string_view json) override { page_->post(json); }
  void send_streams() override;
  bool in_browser() const override { return true; }
  void ask_browser(std::function<void()> done) override { page_->ask_browser(std::move(done)); }
  void after_paint(std::function<void()> done) override { page_->after_paint(std::move(done)); }
  void set_awake(bool awake) override { page_->set_visible(awake); }
  void capture(const std::string& path, std::function<void(std::string error)> done) override;
  void measure(double ms, std::function<void(std::vector<double> frames, std::string error)> done) override;

  void raise() override;
  void resize(SIZE size) override;
  void window_moved() override { page_->window_moved(); }
  void focus() override { page_->focus(); }
  bool has_focus() const override;
  double scale() const override { return page_->scale(); }

 private:
  // The page's callbacks come from inside WebView2, where a page can't be destroyed. So they are passed on later.
  void later(std::function<void(SurfaceClient&)> call);

  void page_loading() override;
  void page_message(std::string text) override;
  void page_lost(bool browser, std::string why) override;
  bool page_key(UINT virtual_key, bool down, bool repeat) override;
  void page_focus(bool has_focus) override { has_focus_ = has_focus; }

  Site& site_;
  std::shared_ptr<SurfaceClient*> client_;  // calls on their way hold a weak reference
  HWND window_ = nullptr;
  bool in_view_ = false;
  std::unique_ptr<WebPage> page_;
  bool has_focus_ = false;
};

}  // namespace dia::win
