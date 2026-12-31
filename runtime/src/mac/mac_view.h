// What a view needs from macOS: views, a clock and the reserved key.
#pragma once

#import <Cocoa/Cocoa.h>

#include <memory>
#include <string>

#include "../view.h"
#include "web_surface.h"

@class DiastoleContainer;

namespace dia::mac {

class MacView final : public View {
 public:
  explicit MacView(Config config);
  ~MacView() override;
  void open();

  void focus_arrived() {
    post([this] { focus(); });
  }

 private:
  NSView* parent() const { return (__bridge NSView*)config_.parent; }
  static NSEvent* on_key(NSEvent* event);

  // View
  void wake_loop() override;
  void start_timer(double ms) override;
  void prepare_browser() override {}
  void place_container(const Bounds& bounds) override;
  void show_container(bool visible) override;
  std::string window_title() override;
  void end_platform() override;

  // CoreHost
  std::unique_ptr<Surface> create_surface(std::shared_ptr<const Package> package, bool engine, SurfaceClient& client) override;
  double start_limit() override;
  void end_browser() override {}  // every page has a process of its own, so there's nothing that all of them wait for
  double now() override;

  Window window() override;
  Usage usage() override;

  DiastoleContainer* container_ = nil;  // inside the app's view: holds the surfaces, shows the background colour
  CFRunLoopSourceRef source_ = nullptr;
  dispatch_queue_t timer_queue_ = nil;
  dispatch_source_t timer_ = nil;
};

}  // namespace dia::mac
