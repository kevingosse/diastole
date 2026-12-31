#include "web_surface.h"

#include <utility>

#include "../web_common.h"
#include "wake_up.h"

namespace dia::gtk {

WebSurface::WebSurface(Site& site, GtkWidget* holder, Size size, uint32_t background, std::string layout, std::shared_ptr<Browser> browser,
                       std::shared_ptr<const Package> package, SurfaceClient& client)
    : site_(site),
      layout_(std::move(layout)),
      client_(std::make_shared<SurfaceClient*>(&client)),
      browser_(browser),
      page_(std::make_unique<WebPage>(std::move(browser), std::move(package), WebPage::Options{background, {}},
                                      static_cast<WebPageClient&>(*this))),
      streams_changed_(new_wake_up([](void* self) { static_cast<WebSurface*>(self)->pass_streams(); }, this)) {
  gtk_widget_set_can_target(widget(), FALSE);  // no mouse for what nobody sees
  gtk_widget_set_parent(widget(), holder);
  // The holder gives it its place with the next layout. Until then it has the same size: a page without one would count as
  // blank, and an app may open its window later.
  const GtkAllocation place{0, 0, size.width, size.height};
  gtk_widget_measure(widget(), GTK_ORIENTATION_HORIZONTAL, -1, nullptr, nullptr, nullptr, nullptr);
  gtk_widget_size_allocate(widget(), &place, -1);
  site_.surface_added(*this);
}

WebSurface::~WebSurface() {
  site_.surface_removed(*this);
  g_source_destroy(streams_changed_);
  g_source_unref(streams_changed_);
  client_.reset();
  if (gtk_widget_get_parent(widget())) gtk_widget_unparent(widget());
}

void WebSurface::later(std::function<void(SurfaceClient&)> call) {
  site_.post([weak = std::weak_ptr(client_), call = std::move(call)] {
    if (const auto client = weak.lock()) call(**client);
  });
}

void WebSurface::page_loading() {
  later([](SurfaceClient& c) { c.surface_loading(); });
}

void WebSurface::page_message(std::string text) {
  later([text = std::move(text)](SurfaceClient& c) { c.surface_message(text); });
}

void WebSurface::page_lost(std::string why) {
  later([why = std::move(why)](SurfaceClient& c) { c.surface_lost(Loss::kSurface, why); });
}

void WebSurface::set_awake(bool awake) {
  awake_ = awake;
  gtk_widget_set_child_visible(widget(), awake);  // a page that isn't mapped counts as hidden, and doesn't paint
  if (awake) pass_streams();
}

void WebSurface::raise() {
  in_view_ = true;
  gtk_widget_set_can_target(widget(), TRUE);
  GtkWidget* const holder = gtk_widget_get_parent(widget());
  gtk_widget_insert_before(widget(), holder, nullptr);  // the last child is in front
  gtk_widget_queue_draw(holder);
}

bool WebSurface::has_focus() const {
  // Also true while the window itself isn't active.
  GtkRoot* const root = gtk_widget_get_root(widget());
  GtkWidget* const focus = root ? gtk_root_get_focus(root) : nullptr;
  return focus && (focus == widget() || gtk_widget_is_ancestor(focus, widget()));
}

double WebSurface::scale() const {
  GtkNative* const native = gtk_widget_get_native(widget());
  GdkSurface* const surface = native ? gtk_native_get_surface(native) : nullptr;
  return (surface ? gdk_surface_get_scale(surface) : gtk_widget_get_scale_factor(widget())) * browser_->zoom();
}

void WebSurface::capture(const std::string& path, std::function<void(std::string error)> done) {
  page_->capture(path_from_utf8(path), std::move(done));
}

void WebSurface::measure(double ms, std::function<void(std::vector<double> frames, std::string error)> done) {
  page_->run_script(web_measure(ms), [done = std::move(done)](const Json& value, std::string error) {
    done(read_frames(value), std::move(error));
  });
}

// ---- streams --------------------------------------------------------------------------------------------------------

void WebSurface::streams_written(std::span<const float> all) {
  std::lock_guard lock(streams_mutex_);
  streams_.assign(all.begin(), all.end());
  if (!std::exchange(streams_are_new_, true)) wake_up(streams_changed_);
}

void WebSurface::send_streams() {
  streams_wanted_ = true;
  pass_streams();
}

void WebSurface::pass_streams() {
  if (!streams_wanted_ || !awake_ || streams_on_their_way_) return;
  std::vector<float> values;
  {
    std::lock_guard lock(streams_mutex_);
    if (!std::exchange(streams_are_new_, false)) return;
    values = streams_;
  }
  streams_on_their_way_ = true;
  // The page is ours, and drops this callback when it goes away.
  page_->post_streams(values, std::exchange(streams_known_, true) ? nullptr : &layout_, [this] {
    streams_on_their_way_ = false;
    pass_streams();
  });
}

}  // namespace dia::gtk
