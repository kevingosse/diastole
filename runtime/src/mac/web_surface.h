// A UI drawn by the system's web view.
#pragma once

#include "web_page.h"

#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "../view_surface.h"

namespace dia::mac {

class WebSurface final : public ViewSurface, WebPageClient {
 public:
  WebSurface(Site& site, NSView* container, Size size, uint32_t background, const std::string& stream_layout,
             std::shared_ptr<const Package> package, SurfaceClient& client);
  ~WebSurface() override;

  std::vector<pid_t> processes() const { return page_->processes(); }

  // Surface
  void stop() override { page_->end(); }
  void send(std::string_view json) override { page_->post(json); }
  void send_streams() override;
  void after_paint(std::function<void()> done) override { page_->after_paint(std::move(done)); }
  void set_awake(bool awake) override;
  void capture(const std::string& path, std::function<void(std::string error)> done) override;
  void measure(double ms, std::function<void(std::vector<double> frames, std::string error)> done) override;

  // ViewSurface
  void raise() override;
  void resize(Size size) override;
  void focus() override;
  bool has_focus() const override;
  double scale() const override { return holder_.window ? holder_.window.backingScaleFactor : 1; }
  void streams_written(std::span<const float> all) override;

 private:
  void page_loading() override;
  void page_message(std::string text) override;
  void page_lost(std::string why) override;
  // Tells the client from the message loop, or not at all if the surface is gone by then.
  void later(std::function<void(SurfaceClient&)> call);
  void push_streams();

  Site& site_;
  const std::string& stream_layout_;
  const std::shared_ptr<SurfaceClient*> client_;  // calls that wait hold a weak pointer to it
  std::shared_ptr<WebSurface*> self_;
  NSView* const holder_;  // holds the page, and has the background colour
  std::unique_ptr<WebPage> page_;
  bool in_view_ = false, awake_ = true;

  std::mutex streams_mutex_;
  std::vector<float> streams_;     // the newest values
  bool streams_changed_ = false;   // and the page doesn't know them yet
  bool streams_wanted_ = false;    // the page has started
  bool layout_sent_ = false, streams_on_their_way_ = false;  // main thread only
};

}  // namespace dia::mac
