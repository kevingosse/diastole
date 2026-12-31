#import <Cocoa/Cocoa.h>
#import <WebKit/WebKit.h>
#import <objc/message.h>

#include <libproc.h>
#include <sys/proc.h>
#include <signal.h>
#include <sys/proc_info.h>
#include <unistd.h>

#include <algorithm>
#include <mach/mach_time.h>
#include <set>
#include <string>

#include "frame_watch.h"
#include "test_window.h"

// Nobody sees it, and still it has to be drawn. It believes that it's in front, or a page in it would never have the focus.
@interface TestWindow : NSWindow
@end
@implementation TestWindow
- (NSWindowOcclusionState)occlusionState {
  return NSWindowOcclusionStateVisible;
}
- (BOOL)isKeyWindow {
  return YES;
}
- (BOOL)canBecomeKeyWindow {
  return YES;
}
- (NSRect)constrainFrameRect:(NSRect)frame toScreen:(NSScreen*)screen {
  return frame;
}
@end

@interface TestContent : NSView
@property(nonatomic) int* keys;
@end
@implementation TestContent
- (BOOL)isFlipped {
  return YES;
}
- (BOOL)acceptsFirstResponder {
  return YES;
}
- (void)keyDown:(NSEvent*)event {
  if (_keys) ++*_keys;
}
@end

namespace {

NSView* as_view(AppWindow window) { return (__bridge NSView*)window; }

NSMutableSet<NSWindow*>* windows() {
  static NSMutableSet<NSWindow*>* const all = [NSMutableSet set];
  return all;
}

void ask_web_views(NSView* view, const char* selector, std::set<pid_t>& ids) {
  const SEL name = sel_registerName(selector);
  if ([view isKindOfClass:WKWebView.class] && [view respondsToSelector:name])
    if (const pid_t process = reinterpret_cast<pid_t (*)(id, SEL)>(objc_msgSend)(view, name)) ids.insert(process);
  for (NSView* const child in view.subviews) ask_web_views(child, selector, ids);
}

// WebKit's helpers are children of launchd, and whoever started this program is held responsible for them. So the web views
// are asked. `known` also has the processes of views that are gone, because they may still run. The newest one comes first.
std::vector<ProcessId> webkit_processes(const char* selector, std::set<pid_t>& known) {
  for (NSWindow* const window in windows()) ask_web_views(window.contentView, selector, known);
  std::vector<std::pair<uint64_t, ProcessId>> found;
  for (const pid_t id : known) {
    proc_bsdinfo info{};
    if (proc_pidinfo(id, PROC_PIDTBSDINFO, 0, &info, sizeof info) != static_cast<int>(sizeof info) || info.pbi_status == SZOMB) continue;
    found.emplace_back(info.pbi_start_tvsec * 1000000 + info.pbi_start_tvusec, static_cast<ProcessId>(id));
  }
  std::sort(found.rbegin(), found.rend());
  std::vector<ProcessId> ids;
  for (const auto& [time, id] : found) ids.push_back(id);
  return ids;
}

rusage_info_v4 usage(ProcessId id) {
  rusage_info_v4 u{};
  proc_pid_rusage(static_cast<pid_t>(id), RUSAGE_INFO_V4, reinterpret_cast<rusage_info_t*>(&u));
  return u;
}

}  // namespace

void prepare_windows() {
  [NSApplication sharedApplication];
  [NSApp setActivationPolicy:NSApplicationActivationPolicyAccessory];
  [NSApp finishLaunching];
}

bool screens_asleep() { return CGDisplayIsAsleep(CGMainDisplayID()); }

AppWindow open_window(int& keys) {
  // Under the picture of the desktop: a window outside of all screens gets no frames.
  TestWindow* const window = [[TestWindow alloc] initWithContentRect:NSMakeRect(0, 0, 1000, 700) styleMask:NSWindowStyleMaskBorderless
                                                             backing:NSBackingStoreBuffered defer:NO];
  window.releasedWhenClosed = NO;
  window.title = @"Diastole tests";
  window.backgroundColor = [NSColor colorWithSRGBRed:1 green:0 blue:1 alpha:1];  // neither a UI nor the view
  window.level = CGWindowLevelForKey(kCGDesktopWindowLevelKey) - 1;
  window.ignoresMouseEvents = YES;
  TestContent* const content = [[TestContent alloc] initWithFrame:NSMakeRect(0, 0, 1000, 700)];
  content.keys = &keys;
  window.contentView = content;
  [window orderBack:nil];
  [windows() addObject:window];
  return (__bridge void*)content;
}

void close_window(AppWindow w) {
  NSWindow* const window = as_view(w).window;
  static_cast<TestContent*>(as_view(w)).keys = nullptr;
  [window close];
  [windows() removeObject:window];
}

double units_per_css_pixel(AppWindow) { return 1; }
double pixel_ratio(AppWindow window) { return as_view(window).window.backingScaleFactor; }

bool take_focus(AppWindow window) { return [as_view(window).window makeFirstResponder:as_view(window)]; }
bool page_has_focus(AppWindow window) {
  NSResponder* const focus = as_view(window).window.firstResponder;
  return focus != as_view(window) && [focus isKindOfClass:NSView.class] && [static_cast<NSView*>(focus) isDescendantOf:as_view(window)];
}
bool is_in_front(AppWindow window) { return NSApp.active && as_view(window).window.mainWindow; }

double run_message() {
  @autoreleasepool {
    const double began = FrameWatch::now_ms();
    if (NSEvent* const event = [NSApp nextEventMatchingMask:NSEventMaskAny untilDate:nil inMode:NSDefaultRunLoopMode dequeue:YES]) {
      [NSApp sendEvent:event];
      return FrameWatch::now_ms() - began;
    }
    return CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0, true) == kCFRunLoopRunHandledSource ? FrameWatch::now_ms() - began : -1;
  }
}

// To wait for real would mean to handle what comes, and then nobody could say how long that took.
void wait_for_message(double ms) { usleep(static_cast<useconds_t>(std::clamp(ms, 0.0, 1.0) * 1000)); }

void press_f12(AppWindow w, Target target, bool reserved, const std::function<bool()>& seen) {
  NSWindow* const window = as_view(w).window;
  // The page is where the focus is, unless the test has moved it away.
  NSResponder* const before = window.firstResponder;
  if (target == Target::kApp) [window makeFirstResponder:as_view(w)];
  unichar character = NSF12FunctionKey;
  NSString* const text = [NSString stringWithCharacters:&character length:1];
  const auto send = [&](NSEventType type) {
    [NSApp sendEvent:[NSEvent keyEventWithType:type location:NSZeroPoint
                                 modifierFlags:NSEventModifierFlagFunction | (reserved ? NSEventModifierFlagCommand | NSEventModifierFlagShift : 0)
                                     timestamp:NSProcessInfo.processInfo.systemUptime windowNumber:window.windowNumber context:nil characters:text
                   charactersIgnoringModifiers:text isARepeat:NO keyCode:111]];
  };
  send(NSEventTypeKeyDown);
  for (const double until = FrameWatch::now_ms() + (seen ? 30000 : 100); FrameWatch::now_ms() < until && !(seen && seen());)
    if (run_message() < 0) wait_for_message(1);
  send(NSEventTypeKeyUp);
  if (target == Target::kPage && window.firstResponder != before && before) [window makeFirstResponder:before];
}

std::vector<ProcessId> browser_processes() { return {}; }
std::vector<ProcessId> page_processes() {
  static std::set<pid_t> known;
  return webkit_processes("_webProcessIdentifier", known);
}
std::vector<ProcessId> graphics_processes() {
  static std::set<pid_t> known;
  return webkit_processes("_gpuProcessIdentifier", known);
}

bool end_process(ProcessId id) { return kill(static_cast<pid_t>(id), SIGKILL) == 0; }
bool freeze_process(ProcessId id) { return kill(static_cast<pid_t>(id), SIGSTOP) == 0; }
bool is_running(ProcessId id) { return kill(static_cast<pid_t>(id), 0) == 0; }

double cpu_time(ProcessId id) {
  const rusage_info_v4 u = usage(id);
  mach_timebase_info_data_t base;
  mach_timebase_info(&base);
  return static_cast<double>(u.ri_user_time + u.ri_system_time) * base.numer / base.denom / 1e6;
}
size_t private_memory(ProcessId id) { return usage(id).ri_phys_footprint; }
ProcessId own_process() { return static_cast<ProcessId>(getpid()); }
size_t count_engine_uis() { return 0; }
