// What a view needs from Linux: a GTK 4 widget, GLib's message loop, a clock and the reserved key.
#pragma once

#include <gtk/gtk.h>

#include <functional>
#include <memory>
#include <string>

#include "../view.h"
#include "holder.h"
#include "web_surface.h"

namespace dia::gtk {

class LinuxView final : public View, HolderClient {
 public:
  explicit LinuxView(Config config);
  ~LinuxView() override;
  bool open(std::string& error);

 private:
  GtkWidget* parent() const { return static_cast<GtkWidget*>(config_.parent); }
  void watch_keys(GtkRoot* root);
  gboolean on_key(guint key, GdkModifierType modifiers, bool down);

  // HolderClient
  void holder_allocated(int width, int height) override;
  GtkAllocation holder_place() const override { return {place_.x, place_.y, place_.width, place_.height}; }
  bool is_in_view(GtkWidget* child) const override;
  void holder_moved(GtkRoot* root) override { watch_keys(root); }
  void holder_focused() override { focus(); }
  void holder_gone() override;

  // View
  void wake_loop() override;
  void start_timer(double ms) override;
  void prepare_browser() override { browser_ = Browser::get(); }
  void place_container(const Bounds& bounds) override;
  void show_container(bool visible) override;
  std::string window_title() override;
  void end_platform() override;

  // CoreHost
  std::unique_ptr<Surface> create_surface(std::shared_ptr<const Package> package, bool engine, SurfaceClient& client) override;
  double start_limit() override { return start_limit_; }
  void end_browser() override {}  // every page has a process of its own, so there's nothing that all of them wait for
  double now() override { return static_cast<double>(g_get_monotonic_time()) / 1000; }  // stands still while the PC sleeps

  Window window() override;
  Usage usage() override;

  GtkWidget* holder_ = nullptr;     // belongs to the parent. Null once GTK has destroyed it
  std::function<void()> take_out_;  // undoes what put it into the parent
  Bounds place_;                    // inside the holder
  bool fills_parent_ = true;        // until the app says where it wants the view
  bool in_layout_ = false;

  GSource* tasks_ = nullptr;
  GSource* timer_ = nullptr;

  GtkEventController* keys_ = nullptr;  // belongs to the window
  bool rescue_key_is_down_ = false;

  std::shared_ptr<Browser> browser_;
  double start_limit_ = 0;
};

}  // namespace dia::gtk
