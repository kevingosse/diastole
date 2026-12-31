// A Surface drawn by WebKitGTK: a widget inside the view's own one.
#pragma once

#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "../view_surface.h"
#include "web_page.h"

namespace dia::gtk {

class WebSurface final : public ViewSurface, WebPageClient {
 public:
  // Becomes a child of `holder`, which draws it out of sight until raise(). `layout` says where each stream is.
  WebSurface(Site& site, GtkWidget* holder, Size size, uint32_t background, std::string layout, std::shared_ptr<Browser> browser,
             std::shared_ptr<const Package> package, SurfaceClient& client);
  ~WebSurface() override;

  GtkWidget* widget() const { return page_->widget(); }
  bool in_view() const { return in_view_; }

  void stop() override { page_->end(); }
  void send(std::string_view json) override { page_->post(json); }
  void send_streams() override;
  void after_paint(std::function<void()> done) override { page_->after_paint(std::move(done)); }
  void set_awake(bool awake) override;
  void capture(const std::string& path, std::function<void(std::string error)> done) override;
  void measure(double ms, std::function<void(std::vector<double> frames, std::string error)> done) override;

  void raise() override;
  void resize(Size) override {}  // the holder does that together with everything else GTK lays out
  void focus() override { gtk_widget_grab_focus(widget()); }
  bool has_focus() const override;
  double scale() const override;
  void streams_written(std::span<const float> all) override;

 private:
  // The page's callbacks come from inside WebKit, where a page can't be destroyed. So they are passed on later.
  void later(std::function<void(SurfaceClient&)> call);
  void page_loading() override;
  void page_message(std::string text) override;
  void page_lost(std::string why) override;

  void pass_streams();

  Site& site_;
  const std::string layout_;
  std::shared_ptr<SurfaceClient*> client_;  // calls on their way hold a weak reference
  const std::shared_ptr<Browser> browser_;
  std::unique_ptr<WebPage> page_;
  bool in_view_ = false, awake_ = true;

  // The page can't look into our memory, so the numbers go there as text. While some are on their way, newer ones wait and
  // replace each other.
  GSource* const streams_changed_;
  std::mutex streams_mutex_;
  std::vector<float> streams_;
  bool streams_are_new_ = false;
  bool streams_wanted_ = false, streams_known_ = false, streams_on_their_way_ = false;  // GTK's thread only
};

}  // namespace dia::gtk
