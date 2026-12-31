#include "web_surface.h"

#import <QuartzCore/QuartzCore.h>

#include <utility>

#include "../web_common.h"
#include "picture.h"
#include "util.h"

// Counts from the top, like the rest of Diastole.
@interface DiastoleSurface : NSView
@end
@implementation DiastoleSurface
- (BOOL)isFlipped {
  return YES;
}
@end

namespace dia::mac {

namespace {

// Everything that happens in here gets onto the screen in the same frame, without the animations that layers like to add.
template <class Change>
void at_once(Change change) {
  [CATransaction begin];
  [CATransaction setDisableActions:YES];
  change();
  [CATransaction commit];
}

NSView* make_holder(NSView* container, Size size, uint32_t background) {
  // Until it's ready, a page waits beside the visible part of the container. A hidden one wouldn't draw.
  NSView* const holder = [[DiastoleSurface alloc] initWithFrame:NSMakeRect(-size.width, 0, size.width, size.height)];
  holder.wantsLayer = YES;
  holder.layer.masksToBounds = YES;
  holder.layer.backgroundColor =
      [NSColor colorWithSRGBRed:(background >> 16 & 255) / 255.0 green:(background >> 8 & 255) / 255.0 blue:(background & 255) / 255.0 alpha:1].CGColor;
  [container addSubview:holder];
  return holder;
}

}  // namespace

WebSurface::WebSurface(Site& site, NSView* container, Size size, uint32_t background, const std::string& stream_layout,
                       std::shared_ptr<const Package> package, SurfaceClient& client)
    : site_(site),
      stream_layout_(stream_layout),
      client_(std::make_shared<SurfaceClient*>(&client)),
      self_(std::make_shared<WebSurface*>(this)),
      holder_(make_holder(container, size, background)),
      page_(std::make_unique<WebPage>(std::move(package), holder_, "", static_cast<WebPageClient&>(*this))) {
  site_.surface_added(*this);
}

WebSurface::~WebSurface() {
  site_.surface_removed(*this);
  self_.reset();
  page_.reset();
  at_once([&] { [holder_ removeFromSuperview]; });
}

void WebSurface::later(std::function<void(SurfaceClient&)> call) {
  site_.post([weak = std::weak_ptr(client_), alive = std::weak_ptr(self_), call = std::move(call)] {
    const auto client = weak.lock();
    if (client && alive.lock()) call(**client);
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

// ---- place, focus, sleep --------------------------------------------------------------------------------------------

void WebSurface::raise() {
  at_once([&] {
    // To add it again would do, too. But then WebKit believes for a moment that the page has no window.
    [holder_.superview sortSubviewsUsingFunction:[](__kindof NSView* a, __kindof NSView* b, void* top) -> NSComparisonResult {
      return a == (__bridge NSView*)top ? NSOrderedDescending : b == (__bridge NSView*)top ? NSOrderedAscending : NSOrderedSame;
    }
                                         context:(__bridge void*)holder_];
    [holder_ setFrameOrigin:NSZeroPoint];
  });
  in_view_ = true;
}

void WebSurface::resize(Size size) {
  at_once([&] { holder_.frame = NSMakeRect(in_view_ ? 0 : -size.width, 0, size.width, size.height); });
}

void WebSurface::focus() {
  if (page_->view()) [holder_.window makeFirstResponder:page_->view()];
}

bool WebSurface::has_focus() const {
  NSResponder* const focus = holder_.window.firstResponder;
  return [focus isKindOfClass:NSView.class] && [static_cast<NSView*>(focus) isDescendantOf:holder_];
}

void WebSurface::set_awake(bool awake) {
  awake_ = awake;
  holder_.hidden = !awake;
  if (awake) push_streams();
}

// ---- pictures and frames --------------------------------------------------------------------------------------------

void WebSurface::capture(const std::string& path, std::function<void(std::string error)> done) {
  page_->need_frames(true);
  const auto take = [this, alive = std::weak_ptr(self_), taken = std::make_shared<bool>(false), file = path_from_utf8(path), done = std::move(done)] {
    if (!alive.lock() || std::exchange(*taken, true)) return;
    save_picture(page_->view(), {.scale = scale()}, file, [this, alive, done](std::string error) {
      if (alive.lock()) page_->need_frames(false);
      done(std::move(error));
    });
  };
  page_->after_paint(take);
  // One that's stuck won't paint any more. The picture shows how far it got.
  dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 3 * NSEC_PER_SEC), dispatch_get_main_queue(), ^{ take(); });
}

void WebSurface::measure(double ms, std::function<void(std::vector<double> frames, std::string error)> done) {
  page_->need_frames(true);
  page_->run_script(web_measure(ms), [this, alive = std::weak_ptr(self_), done = std::move(done)](const Json& value, std::string error) {
    if (alive.lock()) page_->need_frames(false);
    done(read_frames(value), std::move(error));
  });
}

// ---- streams --------------------------------------------------------------------------------------------------------

void WebSurface::streams_written(std::span<const float> all) {
  std::lock_guard lock(streams_mutex_);
  streams_.assign(all.begin(), all.end());
  if (std::exchange(streams_changed_, true) || !streams_wanted_) return;
  site_.post([alive = std::weak_ptr(self_)] {
    if (const auto self = alive.lock()) (*self)->push_streams();
  });
}

void WebSurface::send_streams() {
  {
    std::lock_guard lock(streams_mutex_);
    streams_wanted_ = true;
  }
  push_streams();
}

// One call at a time, so that a busy page gets the newest numbers instead of all of them.
void WebSurface::push_streams() {
  if (!awake_ || streams_on_their_way_) return;
  std::vector<float> values;
  {
    std::lock_guard lock(streams_mutex_);
    if (!streams_wanted_ || !std::exchange(streams_changed_, false)) return;
    values = streams_;
  }
  streams_on_their_way_ = true;
  page_->post_streams(values, std::exchange(layout_sent_, true) ? std::string() : stream_layout_, [alive = std::weak_ptr(self_)] {
    const auto self = alive.lock();
    if (!self) return;
    (*self)->streams_on_their_way_ = false;
    (*self)->push_streams();
  });
}

}  // namespace dia::mac
