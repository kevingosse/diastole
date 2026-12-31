#include "mac_view.h"

#include <algorithm>
#include <set>
#include <utility>
#include <vector>

#include "processes.h"
#include "util.h"

@interface DiastoleContainer : NSView
@property(nonatomic) dia::mac::MacView* owner;  // null once it's closed
@end

@implementation DiastoleContainer
- (BOOL)isFlipped {
  return YES;
}
- (BOOL)acceptsFirstResponder {
  return YES;
}
- (BOOL)becomeFirstResponder {
  if (_owner) _owner->focus_arrived();
  return YES;
}
@end

namespace dia {

bool View::check_parent(void* parent, std::string& error) {
  if (!parent) error = "parent is missing: it has to be an NSView";
  else if (!NSThread.isMainThread) error = "macOS only allows views on the main thread";
  else return true;
  return false;
}

std::shared_ptr<View> View::open(Config config, std::string&) {
  const auto view = std::make_shared<mac::MacView>(std::move(config));
  view->open();
  return view;
}

namespace mac {

namespace {

constexpr double kFirstStartMs = 30000;  // WebKit's processes start with the first page, and on a busy Mac that takes a while
constexpr double kStartMs = 10000;

// One for all views of the app: it sees keys before anybody else does.
struct KeyWatch {
  id monitor = nil;
  std::vector<std::pair<MacView*, NSView*>> views;
};
KeyWatch& key_watch() {
  static KeyWatch watch;
  return watch;
}

bool is_rescue_key(NSEvent* event) {
  constexpr NSEventModifierFlags all = NSEventModifierFlagCommand | NSEventModifierFlagShift | NSEventModifierFlagControl | NSEventModifierFlagOption;
  return event.keyCode == 111 /* F12 */ && (event.modifierFlags & all) == (NSEventModifierFlagCommand | NSEventModifierFlagShift);
}

}  // namespace

// ---- opening and closing --------------------------------------------------------------------------------------------

MacView::MacView(Config config) : View(std::move(config)) {}

void MacView::open() {
  const uint32_t c = config_.background;  // seen until the first UI is ready
  container_ = [[DiastoleContainer alloc] initWithFrame:NSZeroRect];
  container_.owner = this;
  container_.wantsLayer = YES;
  container_.layer.masksToBounds = YES;
  container_.layer.backgroundColor =
      [NSColor colorWithSRGBRed:(c >> 16 & 255) / 255.0 green:(c >> 8 & 255) / 255.0 blue:(c & 255) / 255.0 alpha:1].CGColor;
  // If the parent changes its size, everything stays where it is, seen from the upper left corner.
  container_.autoresizingMask = NSViewMaxXMargin | (parent().flipped ? NSViewMaxYMargin : NSViewMinYMargin);
  const NSSize room = parent().bounds.size;
  bounds_ = {0, 0, static_cast<int>(room.width), static_cast<int>(room.height)};
  place_container(bounds_);
  [parent() addSubview:container_];

  // The main queue would be simpler, but it stands still while an event handler runs a message loop of its own.
  CFRunLoopSourceContext context{};
  context.info = this;
  context.perform = [](void* self) {
    @autoreleasepool {
      auto* const view = static_cast<MacView*>(self);
      const auto alive = view->shared_from_this();  // an event handler may close it
      view->run_tasks();
    }
  };
  source_ = CFRunLoopSourceCreate(nullptr, 0, &context);
  CFRunLoopAddSource(CFRunLoopGetMain(), source_, kCFRunLoopCommonModes);

  timer_queue_ = dispatch_queue_create("Diastole timer", DISPATCH_QUEUE_SERIAL);
  timer_ = dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER, 0, 0, timer_queue_);
  dispatch_source_set_event_handler(timer_, ^{
    time_is_up();
  });
  dispatch_source_set_timer(timer_, DISPATCH_TIME_FOREVER, DISPATCH_TIME_FOREVER, 0);
  dispatch_resume(timer_);

  KeyWatch& keys = key_watch();
  keys.views.push_back({this, container_});
  if (!keys.monitor)
    keys.monitor = [NSEvent addLocalMonitorForEventsMatchingMask:NSEventMaskKeyDown | NSEventMaskKeyUp handler:^NSEvent*(NSEvent* event) {
      return on_key(event);
    }];
  begin();
}

MacView::~MacView() { close(); }

void MacView::end_platform() {
  KeyWatch& keys = key_watch();
  std::erase_if(keys.views, [this](const auto& v) { return v.first == this; });
  if (keys.views.empty() && keys.monitor) [NSEvent removeMonitor:std::exchange(keys.monitor, nil)];
  container_.owner = nullptr;
  [container_ removeFromSuperview];
  if (timer_) {
    dispatch_source_cancel(timer_);
    dispatch_sync(timer_queue_, ^{});  // waits for a call that's just under way
    timer_ = nil;
  }
  if (source_) {
    CFRunLoopSourceInvalidate(source_);
    CFRelease(std::exchange(source_, nullptr));
  }
}

// ---- views ----------------------------------------------------------------------------------------------------------

// Wherever the focus is, and even if the page is stuck.
NSEvent* MacView::on_key(NSEvent* event) {
  if (!is_rescue_key(event)) return event;
  bool ours = false;
  for (const auto& [view, container] : key_watch().views) {
    if (!container.window || container.window != event.window) continue;
    ours = true;
    if (event.type == NSEventTypeKeyDown && !event.ARepeat) view->rescue_key_pressed();
  }
  return ours ? nil : event;
}

void MacView::place_container(const Bounds& b) {
  const NSRect room = parent().bounds;
  const CGFloat width = std::max(0, b.width), height = std::max(0, b.height);
  const CGFloat y = parent().flipped ? NSMinY(room) + b.y : NSMaxY(room) - b.y - height;
  container_.frame = NSMakeRect(NSMinX(room) + b.x, y, width, height);
}

void MacView::show_container(bool visible) { container_.hidden = !visible; }

std::string MacView::window_title() { return to_utf8(parent().window.title ?: @""); }

// ---- the message loop and the clock ---------------------------------------------------------------------------------

void MacView::wake_loop() {
  if (!source_) return;
  CFRunLoopSourceSignal(source_);
  CFRunLoopWakeUp(CFRunLoopGetMain());
}

// This clock stands still while the Mac sleeps, so nobody is blamed for not answering meanwhile.
double MacView::now() { return static_cast<double>(clock_gettime_nsec_np(CLOCK_UPTIME_RAW)) / 1e6; }

void MacView::start_timer(double ms) {
  const dispatch_time_t when = ms == kNever ? DISPATCH_TIME_FOREVER : dispatch_time(DISPATCH_TIME_NOW, static_cast<int64_t>(ms * 1e6));
  // May be 5 % late, together with others.
  dispatch_source_set_timer(timer_, when, DISPATCH_TIME_FOREVER, ms == kNever ? 0 : static_cast<uint64_t>(ms * 1e6 / 20));
}

// ---- surfaces -------------------------------------------------------------------------------------------------------

std::unique_ptr<Surface> MacView::create_surface(std::shared_ptr<const Package> package, bool, SurfaceClient& client) {
  return std::make_unique<WebSurface>(static_cast<ViewSurface::Site&>(*this), container_, page_size(), config_.background, stream_layout(),
                                      std::move(package), client);
}

double MacView::start_limit() { return surfaces().size() > 1 ? kStartMs : kFirstStartMs; }

// ---- for the tools --------------------------------------------------------------------------------------------------

MacView::Window MacView::window() {
  const Size size = page_size();
  NSWindow* const window = container_.window;
  return {static_cast<double>(size.width), static_cast<double>(size.height), window ? window.backingScaleFactor : 1, backend()};
}

MacView::Usage MacView::usage() {
  std::set<pid_t> ids{getpid()};
  for (const ViewSurface* s : surfaces())
    for (const pid_t id : static_cast<const WebSurface*>(s)->processes()) ids.insert(id);
  const ProcessUsage sum = usage_of(ids);
  return {sum.cpu_ms, sum.memory_mb, CGDisplayIsAsleep(CGMainDisplayID()) != 0};
}

}  // namespace mac

}  // namespace dia
