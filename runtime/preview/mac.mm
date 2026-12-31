// diastole-preview on macOS: a WKWebView in a window that nobody sees. Input comes as events that no hardware sent.
//
// This is a tool for agents and never part of an app, so it may use things that WebKit has but doesn't document.

#import <Cocoa/Cocoa.h>
#import <objc/message.h>

#include <cmath>
#include <memory>
#include <string>
#include <string_view>
#include <utility>

#include "../src/mac/picture.h"
#include "../src/mac/util.h"
#include "../src/mac/web_page.h"
#include "driver.h"

// Believes that it's in front and has the focus. Otherwise there would be no focus rings, no caret and no hover.
@interface PreviewWindow : NSWindow
@end
@implementation PreviewWindow
- (BOOL)isKeyWindow {
  return YES;
}
- (BOOL)isMainWindow {
  return YES;
}
- (BOOL)canBecomeKeyWindow {
  return YES;
}
- (NSRect)constrainFrameRect:(NSRect)frame toScreen:(NSScreen*)screen {
  return frame;  // stays where it is
}
@end

// Keys with Command go to the active window, and ours never is.
@interface PreviewApplication : NSApplication
@end
@implementation PreviewApplication
- (void)sendEvent:(NSEvent*)event {
  if (event.type == NSEventTypeKeyDown && event.modifierFlags & NSEventModifierFlagCommand && [event.window performKeyEquivalent:event]) return;
  [super sendEvent:event];
}
@end

namespace dia::preview {

namespace {

template <class... Arguments>
void call(id object, const char* selector, Arguments... arguments) {
  const SEL name = sel_registerName(selector);
  if ([object respondsToSelector:name]) reinterpret_cast<void (*)(id, SEL, Arguments...)>(objc_msgSend)(object, name, arguments...);
}

NSEventModifierFlags flags_for(int modifiers) {
  return (modifiers & kAlt ? NSEventModifierFlagOption : 0) | (modifiers & kControl ? NSEventModifierFlagControl : 0) |
         (modifiers & kMeta ? NSEventModifierFlagCommand : 0) | (modifiers & kShift ? NSEventModifierFlagShift : 0);
}

// macOS counts the keys of a US keyboard in the order of their wires. `characters` is what a key without a letter sends.
struct MacKey {
  std::string_view code;
  unsigned short number;
  unichar character;
};
constexpr MacKey kKeys[] = {
    {"KeyA", 0, 0}, {"KeyS", 1, 0}, {"KeyD", 2, 0}, {"KeyF", 3, 0}, {"KeyH", 4, 0}, {"KeyG", 5, 0}, {"KeyZ", 6, 0}, {"KeyX", 7, 0},
    {"KeyC", 8, 0}, {"KeyV", 9, 0}, {"KeyB", 11, 0}, {"KeyQ", 12, 0}, {"KeyW", 13, 0}, {"KeyE", 14, 0}, {"KeyR", 15, 0}, {"KeyY", 16, 0},
    {"KeyT", 17, 0}, {"Digit1", 18, 0}, {"Digit2", 19, 0}, {"Digit3", 20, 0}, {"Digit4", 21, 0}, {"Digit6", 22, 0}, {"Digit5", 23, 0},
    {"Equal", 24, 0}, {"Digit9", 25, 0}, {"Digit7", 26, 0}, {"Minus", 27, 0}, {"Digit8", 28, 0}, {"Digit0", 29, 0}, {"BracketRight", 30, 0},
    {"KeyO", 31, 0}, {"KeyU", 32, 0}, {"BracketLeft", 33, 0}, {"KeyI", 34, 0}, {"KeyP", 35, 0}, {"KeyL", 37, 0}, {"KeyJ", 38, 0},
    {"Quote", 39, 0}, {"KeyK", 40, 0}, {"Semicolon", 41, 0}, {"Backslash", 42, 0}, {"Comma", 43, 0}, {"Slash", 44, 0}, {"KeyN", 45, 0},
    {"KeyM", 46, 0}, {"Period", 47, 0}, {"Space", 49, 0}, {"Backquote", 50, 0}, {"Enter", 36, '\r'}, {"Tab", 48, '\t'},
    {"Backspace", 51, 0x7F}, {"Escape", 53, 0x1B}, {"MetaLeft", 55, 0}, {"ShiftLeft", 56, 0}, {"CapsLock", 57, 0}, {"AltLeft", 58, 0},
    {"ControlLeft", 59, 0}, {"ContextMenu", 110, 0}, {"Insert", 114, NSInsertFunctionKey}, {"Home", 115, NSHomeFunctionKey},
    {"PageUp", 116, NSPageUpFunctionKey}, {"Delete", 117, NSDeleteFunctionKey}, {"End", 119, NSEndFunctionKey},
    {"PageDown", 121, NSPageDownFunctionKey}, {"ArrowLeft", 123, NSLeftArrowFunctionKey}, {"ArrowRight", 124, NSRightArrowFunctionKey},
    {"ArrowDown", 125, NSDownArrowFunctionKey}, {"ArrowUp", 126, NSUpArrowFunctionKey}, {"F1", 122, NSF1FunctionKey},
    {"F2", 120, NSF2FunctionKey}, {"F3", 99, NSF3FunctionKey}, {"F4", 118, NSF4FunctionKey}, {"F5", 96, NSF5FunctionKey},
    {"F6", 97, NSF6FunctionKey}, {"F7", 98, NSF7FunctionKey}, {"F8", 100, NSF8FunctionKey}, {"F9", 101, NSF9FunctionKey},
    {"F10", 109, NSF10FunctionKey}, {"F11", 103, NSF11FunctionKey}, {"F12", 111, NSF12FunctionKey},
};
constexpr MacKey kUnknown = {"", 0xFFFF, 0};

const MacKey& find_mac_key(std::string_view code) {
  for (const MacKey& k : kKeys)
    if (k.code == code) return k;
  return kUnknown;
}

class MacPage final : public Page, mac::WebPageClient {
 public:
  // Pictures come from the system, which draws as many pixels for a point as the screen has. If somebody wants more of them, or
  // fewer, the window gets larger or smaller, and everything in it.
  MacPage(const Options& options, Client& client)
      : client_(client), scale_(options.scale), zoom_(options.scale / pixels_of(leftmost_screen())), size_(NSMakeSize(options.width * zoom_, options.height * zoom_)) {
    // Under the picture of the desktop, and beside the screens except for one point: macOS 26 takes no pictures of a window
    // that's completely outside.
    NSScreen* const leftmost = leftmost_screen();
    const double width = std::ceil(size_.width), height = std::ceil(size_.height);
    window_ = [[PreviewWindow alloc] initWithContentRect:NSMakeRect(NSMinX(leftmost.frame) + 1 - width, NSMinY(leftmost.frame), width, height)
                                               styleMask:NSWindowStyleMaskBorderless
                                                 backing:NSBackingStoreBuffered
                                                   defer:NO];
    window_.releasedWhenClosed = NO;
    window_.hasShadow = NO;
    window_.level = CGWindowLevelForKey(kCGDesktopWindowLevelKey) - 1;
    window_.ignoresMouseEvents = YES;
    window_.collectionBehavior = NSWindowCollectionBehaviorStationary | NSWindowCollectionBehaviorIgnoresCycle | NSWindowCollectionBehaviorCanJoinAllSpaces;
    const uint32_t c = options.background;
    window_.backgroundColor = [NSColor colorWithSRGBRed:(c >> 16 & 255) / 255.0 green:(c >> 8 & 255) / 255.0 blue:(c & 255) / 255.0 alpha:1];
    // macOS 26 multiplies the ratio with the view's scale, but only for scripts.
    const std::string ratio = "Object.defineProperty(window, 'devicePixelRatio', { get: () => " + std::to_string(scale_) + ", configurable: true });\n";
    page_ = std::make_shared<mac::WebPage>(options.package, window_.contentView, zoom_ == 1 ? options.init : ratio + options.init, static_cast<mac::WebPageClient&>(*this));
    WKWebView* const view = page_->view();
    call(view, "_setWindowOcclusionDetectionEnabled:", static_cast<BOOL>(NO));  // or it wouldn't draw down there
    view.autoresizingMask = NSViewNotSizable;
    view.frame = NSMakeRect(0, height - size_.height, size_.width, size_.height);  // may have half points, a window can't
    if (zoom_ != 1) {
      // Laid out as if the window had its normal size, and then drawn in this one. pageZoom would change the widths of texts.
      constexpr NSInteger kLayoutFromViewScale = 2;
      call(view, "_setLayoutMode:", kLayoutFromViewScale);
      call(view, "_setViewScale:", static_cast<CGFloat>(zoom_));
      call(view, "_setOverrideDeviceScaleFactor:", static_cast<CGFloat>(scale_));
    }
    [window_ orderFrontRegardless];
    [window_ makeFirstResponder:view];
  }

  ~MacPage() override {
    page_.reset();
    [window_ orderOut:nil];
  }

  void stop() override { page_->end(); }
  void post(const std::string& message) override { page_->post(message); }
  void post_streams(const std::vector<float>& values, const Json& layout) override {
    page_->post_streams(values, to_json(Json::object().set("streams", layout)), [] {});
  }

  void eval(const std::string& text, std::function<void(Json, std::string)> done) override {
    if (!page_->view()) return;
    const std::string script = text;  // a block doesn't copy what a reference refers to
    // Most of the time it's an expression. An exception comes with its place, like in Chromium.
    const std::string body = "try { return JSON.stringify({ value: await (" + script +
                             "\n) }); } catch (e) { return JSON.stringify({ error: e instanceof Error ? `${e.name}: ${e.message}\\n${e.stack}` : String(e) }); }";
    [page_->view() callAsyncJavaScript:mac::to_ns(body)
                             arguments:nil
                               inFrame:nil
                        inContentWorld:WKContentWorld.pageWorld
                     completionHandler:^(id result, NSError* error) {
                       if (error) return is_syntax_error(error) ? run_statements(script, done) : done({}, reason(error));
                       Json r;
                       if ([result isKindOfClass:NSString.class]) parse_json(mac::to_utf8(result), r);
                       if (const Json* e = r.find("error")) return done({}, e->is_string() ? e->string() : "the script threw");
                       const Json* value = r.find("value");
                       done(value ? *value : Json(), "");
                     }];
  }

  void mouse(const Mouse& m, Done done) override {
    WKWebView* const view = page_->view();
    if (!view) return;
    if (m.type == Mouse::Type::kWheel) {
      [view scrollWheel:wheel_event(m)];
      return settle(std::move(done));
    }
    const int button = m.type == Mouse::Type::kMove ? m.buttons : m.button;
    const bool right = button & 2, middle = !(button & 3) && button & 4;
    NSEventType type = NSEventTypeMouseMoved;
    if (m.type == Mouse::Type::kDown) type = right ? NSEventTypeRightMouseDown : middle ? NSEventTypeOtherMouseDown : NSEventTypeLeftMouseDown;
    if (m.type == Mouse::Type::kUp) type = right ? NSEventTypeRightMouseUp : middle ? NSEventTypeOtherMouseUp : NSEventTypeLeftMouseUp;
    if (m.type == Mouse::Type::kMove && m.buttons)
      type = right ? NSEventTypeRightMouseDragged : middle ? NSEventTypeOtherMouseDragged : NSEventTypeLeftMouseDragged;
    NSEvent* const event = [NSEvent mouseEventWithType:type
                                              location:place_of(m)
                                         modifierFlags:flags_for(m.modifiers)
                                             timestamp:NSProcessInfo.processInfo.systemUptime
                                          windowNumber:window_.windowNumber
                                               context:nil
                                           eventNumber:++events_
                                            clickCount:m.type == Mouse::Type::kMove ? 0 : m.clicks
                                              pressure:m.buttons ? 1 : 0];
    switch (type) {
      case NSEventTypeLeftMouseDown: [view mouseDown:event]; break;
      case NSEventTypeLeftMouseUp: [view mouseUp:event]; break;
      case NSEventTypeLeftMouseDragged: [view mouseDragged:event]; break;
      case NSEventTypeRightMouseDown: [view rightMouseDown:event]; break;
      case NSEventTypeRightMouseUp: [view rightMouseUp:event]; break;
      case NSEventTypeRightMouseDragged: [view rightMouseDragged:event]; break;
      case NSEventTypeOtherMouseDown: [view otherMouseDown:event]; break;
      case NSEventTypeOtherMouseUp: [view otherMouseUp:event]; break;
      case NSEventTypeOtherMouseDragged: [view otherMouseDragged:event]; break;
      default: [view mouseMoved:event];
    }
    settle(std::move(done));
  }

  void key(const KeyStroke& s, Done done) override {
    WKWebView* const view = page_->view();
    if (!view) return;
    const MacKey& known = find_mac_key(s.key.code);
    unichar character = known.character;
    if (known.code == "Tab" && s.modifiers & kShift) character = NSBackTabCharacter;
    NSString* const text = character ? [NSString stringWithCharacters:&character length:1] : mac::to_ns(s.key.text);
    const bool is_modifier = s.key.modifier != 0;
    NSEvent* const event = [NSEvent keyEventWithType:is_modifier ? NSEventTypeFlagsChanged : s.down ? NSEventTypeKeyDown : NSEventTypeKeyUp
                                            location:NSZeroPoint
                                       modifierFlags:flags_for(s.modifiers)
                                           timestamp:NSProcessInfo.processInfo.systemUptime
                                        windowNumber:window_.windowNumber
                                             context:nil
                                          characters:is_modifier ? @"" : text
                         charactersIgnoringModifiers:is_modifier ? @"" : text
                                           isARepeat:NO
                                             keyCode:known.number];
    if (is_modifier) [view flagsChanged:event];
    else if (s.modifiers & kMeta) [NSApp sendEvent:event];
    else if (s.down) [view keyDown:event];
    else [view keyUp:event];
    settle(std::move(done));
  }

  void type(const std::string& text, Done done) override {
    if (!page_->view()) return;
    call(page_->view(), "insertText:replacementRange:", mac::to_ns(text), NSMakeRange(NSNotFound, 0));
    settle(std::move(done));
  }

  void capture(const std::filesystem::path& file, const std::optional<std::array<double, 4>>& clip, Done done) override {
    if (!page_->view()) return;
    // What the last request changed has to be drawn first.
    page_->after_paint([this, file, clip, done = std::move(done)] {
      mac::Picture picture{.scale = scale_ / zoom_};
      if (clip) picture.clip = NSMakeRect((*clip)[0] * zoom_, (*clip)[1] * zoom_, (*clip)[2] * zoom_, (*clip)[3] * zoom_);
      mac::save_picture(page_->view(), picture, file, done);
    });
  }

 private:
  static NSScreen* leftmost_screen() {
    NSScreen* leftmost = NSScreen.screens.firstObject;
    for (NSScreen* const s in NSScreen.screens)
      if (NSMinX(s.frame) < NSMinX(leftmost.frame)) leftmost = s;
    return leftmost;
  }
  static double pixels_of(NSScreen* screen) { return screen ? static_cast<double>(screen.backingScaleFactor) : 1; }  // for a point

  static std::string reason(NSError* error) { return mac::to_utf8(error.userInfo[@"WKJavaScriptExceptionMessage"] ?: error.localizedDescription); }
  // Then nothing of it has run. An error of that kind at run time is caught by the script.
  static bool is_syntax_error(NSError* error) { return reason(error).starts_with("SyntaxError"); }

  void run_statements(const std::string& script, std::function<void(Json, std::string)> done) {
    if (!page_->view()) return;
    [page_->view() evaluateJavaScript:mac::to_ns(script) completionHandler:^(id result, NSError* error) {
      if (error) return done({}, reason(error));
      Json value;
      if (result)
        if (NSData* const json = [NSJSONSerialization dataWithJSONObject:result options:NSJSONWritingFragmentsAllowed error:nil])
          parse_json({static_cast<const char*>(json.bytes), json.length}, value);
      done(value, "");
    }];
  }

  NSPoint place_of(const Mouse& m) const { return NSMakePoint(m.x * zoom_, size_.height - m.y * zoom_); }

  NSEvent* wheel_event(const Mouse& m) {
    CGEventRef const raw = CGEventCreateScrollWheelEvent2(nullptr, kCGScrollEventUnitPixel, 2, static_cast<int32_t>(std::lround(-m.dy)),
                                                          static_cast<int32_t>(std::lround(-m.dx)), 0);
    // Such an event knows no window, only a place on the screen, counted from the top of the first one. WebKit takes it for one
    // in its window.
    const NSPoint place = place_of(m);
    CGEventSetLocation(raw, CGPointMake(place.x, NSMaxY(NSScreen.screens.firstObject.frame) - place.y));
    CGEventSetFlags(raw, static_cast<CGEventFlags>(flags_for(m.modifiers)));
    NSEvent* const event = [NSEvent eventWithCGEvent:raw];
    CFRelease(raw);
    return event;
  }

  // Input is on its way to the page's process. A script sent now arrives after it.
  void settle(Done done) {
    page_->run_script("0", [done = std::move(done)](const Json&, const std::string&) { done(""); });
  }

  void page_loading() override { client_.page_loading(); }
  void page_message(std::string text) override { client_.page_message(std::move(text)); }
  void page_lost(std::string why) override { client_.page_lost(std::move(why)); }

  Client& client_;
  const double scale_, zoom_;  // pixels and points for each CSS pixel
  const NSSize size_;          // points
  PreviewWindow* window_ = nil;
  std::shared_ptr<mac::WebPage> page_;
  NSInteger events_ = 0;
};

class MacHost final : public Host {
 public:
  void run() {
    driver_.start();
    [NSApp run];
    driver_.close_page();
  }

 private:
  std::unique_ptr<Page> open_page(const Page::Options& options, Page::Client& client) override { return std::make_unique<MacPage>(options, client); }
  double patience() override { return 30000; }
  void end_browser() override {}  // every page has a process of its own

  void post(std::function<void()> task) override {
    dispatch_async(dispatch_get_main_queue(), ^{
      task();
    });
  }
  double now() override { return static_cast<double>(clock_gettime_nsec_np(CLOCK_UPTIME_RAW)) / 1e6; }

  void start_timer(double ms) override {
    if (timer_) dispatch_source_cancel(timer_);
    timer_ = nil;
    if (ms <= 0) return;
    timer_ = dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER, 0, 0, dispatch_get_main_queue());
    dispatch_source_set_timer(timer_, dispatch_time(DISPATCH_TIME_NOW, static_cast<int64_t>(ms * 1e6)), DISPATCH_TIME_FOREVER, 0);
    dispatch_source_set_event_handler(timer_, ^{
      start_timer(0);
      driver_.time_is_up();
    });
    dispatch_resume(timer_);
  }

  void quit() override {
    [NSApp stop:nil];
    // It only stops after the next event.
    [NSApp postEvent:[NSEvent otherEventWithType:NSEventTypeApplicationDefined location:NSZeroPoint modifierFlags:0 timestamp:0 windowNumber:0
                                         context:nil subtype:0 data1:0 data2:0]
             atStart:YES];
  }

  dispatch_source_t timer_ = nil;
  Driver driver_{*this};
};

}  // namespace

}  // namespace dia::preview

int main() {
  @autoreleasepool {
    [PreviewApplication sharedApplication];
    [NSApp setActivationPolicy:NSApplicationActivationPolicyAccessory];  // no icon in the Dock
    dia::preview::MacHost().run();
  }
  return 0;
}
