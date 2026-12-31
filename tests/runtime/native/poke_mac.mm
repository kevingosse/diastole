// Lets the scripts use a running program on macOS, like dia-poke on Windows. The tests load it into the demo app with
// DYLD_INSERT_LIBRARIES. It reads one command per line from the standard input and answers each with a line "poke <result>":
//
//   click <x> <y>     in CSS pixels of the page
//   double <x> <y>    a double click
//   type <text>       plain letters, to the field that was clicked last
//   press <key>       a letter, a digit, Tab, Enter, Escape, Space, Up, Down, Left, Right, Home, End, PageUp, PageDown
//   key               the reserved key, sent to the page
//   minimize | restore | close
//   shape             says whether the window is normal, maximized or minimized
//
// With DIA_LIST_WINDOWS=1 it does nothing of that. It writes a line "window: <class>" for every window that the program opens.

#import <Cocoa/Cocoa.h>
#import <WebKit/WebKit.h>
#import <objc/runtime.h>

#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <map>
#include <sstream>
#include <string>

namespace {

NSWindow* app_window() {
  for (NSWindow* const w in NSApp.windows)
    if (w.styleMask & NSWindowStyleMaskTitled) return w;
  return nil;
}

// The page that a real click would reach. The next one may already wait beside it.
WKWebView* page_at(NSWindow* window, double x, double y) {
  NSView* const content = window.contentView;
  for (NSView* v = [content hitTest:NSMakePoint(x, content.bounds.size.height - y)]; v; v = v.superview)
    if ([v isKindOfClass:WKWebView.class]) return static_cast<WKWebView*>(v);
  return nil;
}

NSTimeInterval now() { return NSProcessInfo.processInfo.systemUptime; }

void click(WKWebView* page, double x, double y, int count) {
  const NSPoint place = [page convertPoint:NSMakePoint(x, page.flipped ? y : page.bounds.size.height - y) toView:nil];
  const auto event = [&](NSEventType type, int clicks) {
    return [NSEvent mouseEventWithType:type location:place modifierFlags:0 timestamp:now() windowNumber:page.window.windowNumber context:nil
                           eventNumber:0 clickCount:clicks pressure:type == NSEventTypeLeftMouseDown ? 1 : 0];
  };
  [page mouseMoved:event(NSEventTypeMouseMoved, 0)];
  for (int i = 1; i <= count; ++i) {
    [page.window makeFirstResponder:page];
    [page mouseDown:event(NSEventTypeLeftMouseDown, i)];
    [page mouseUp:event(NSEventTypeLeftMouseUp, i)];
  }
}

void press(WKWebView* page, NSString* text, unsigned short code, NSEventModifierFlags held) {
  for (const NSEventType type : {NSEventTypeKeyDown, NSEventTypeKeyUp}) {
    NSEvent* const event = [NSEvent keyEventWithType:type location:NSZeroPoint modifierFlags:held timestamp:now()
                                        windowNumber:page.window.windowNumber context:nil characters:text charactersIgnoringModifiers:text
                                           isARepeat:NO keyCode:code];
    if (held) [NSApp sendEvent:event];  // the runtime sees it first, like a real one
    else if (type == NSEventTypeKeyDown) [page keyDown:event];
    else [page keyUp:event];
  }
}

struct Key {
  unsigned short code;
  unichar character;
};
const std::map<std::string, Key> kKeys = {
    {"Tab", {48, '\t'}}, {"Enter", {36, '\r'}}, {"Escape", {53, 0x1B}}, {"Space", {49, ' '}}, {"Up", {126, NSUpArrowFunctionKey}},
    {"Down", {125, NSDownArrowFunctionKey}}, {"Left", {123, NSLeftArrowFunctionKey}}, {"Right", {124, NSRightArrowFunctionKey}},
    {"Home", {115, NSHomeFunctionKey}}, {"End", {119, NSEndFunctionKey}}, {"PageUp", {116, NSPageUpFunctionKey}},
    {"PageDown", {121, NSPageDownFunctionKey}}, {"Backspace", {51, NSDeleteCharacter}}, {"Delete", {117, NSDeleteFunctionKey}},
};

// Puts another window in front. The app's window says that it can always be seen, because tests keep it behind the desktop
// picture. Now it has to tell the truth.
NSWindow* g_cover = nil;
Method occlusion(NSWindow* window) { return class_getInstanceMethod(window.class, @selector(occlusionState)); }
IMP g_pretends = nullptr;
void cover(NSWindow* window) {
  g_pretends = method_setImplementation(occlusion(window), class_getMethodImplementation(NSWindow.class, @selector(occlusionState)));
  g_cover = [[NSWindow alloc] initWithContentRect:NSInsetRect(window.frame, -20, -20) styleMask:NSWindowStyleMaskBorderless backing:NSBackingStoreBuffered defer:NO];
  g_cover.releasedWhenClosed = NO;
  g_cover.backgroundColor = NSColor.grayColor;
  g_cover.level = window.level;
  g_cover.ignoresMouseEvents = YES;
  [g_cover orderWindow:NSWindowAbove relativeTo:window.windowNumber];
}
void uncover(NSWindow* window) {
  method_setImplementation(occlusion(window), g_pretends);
  [g_cover close];
  g_cover = nil;
  [NSNotificationCenter.defaultCenter postNotificationName:NSWindowDidChangeOcclusionStateNotification object:window];
}

// Returns what to answer.
std::string run(const std::string& line) {
  std::istringstream words(line);
  std::string what;
  words >> what;
  NSWindow* const window = app_window();
  if (!window) return "failed: the app has no window";
  if (what == "minimize") return [window miniaturize:nil], "ok";
  if (what == "restore") return [window deminiaturize:nil], "ok";
  if (what == "cover") return cover(window), "ok";
  if (what == "uncover") return uncover(window), "ok";
  if (what == "covered") return window.occlusionState & NSWindowOcclusionStateVisible ? "no" : "yes";
  if (what == "close") return [window performSelector:@selector(performClose:) withObject:nil afterDelay:0], "ok";
  if (what == "shape") return window.miniaturized ? "minimized" : window.zoomed ? "maximized" : "normal";

  double x = 1, y = 1;
  const bool clicked = (what == "click" || what == "double") && words >> x >> y;
  WKWebView* const page = page_at(window, x, y);
  if (!page) return "failed: there is no page";
  if (clicked) return click(page, x, y, what == "double" ? 2 : 1), "ok";
  if (what == "key") return press(page, @"\uF70F", 111, NSEventModifierFlagCommand | NSEventModifierFlagShift), "ok";
  std::string text;
  std::getline(words >> std::ws, text);
  if (what == "type") {
    for (const char c : text) press(page, [NSString stringWithFormat:@"%c", c], 0xFFFF, 0);
    return "ok";
  }
  if (what == "press") {
    if (text.size() == 1) return press(page, @(text.c_str()), 0xFFFF, 0), "ok";
    const auto key = kKeys.find(text);
    if (key != kKeys.end()) return press(page, [NSString stringWithCharacters:&key->second.character length:1], key->second.code, 0), "ok";
  }
  return "failed: unknown command " + line;
}

// Not with std::cin or stdin: somebody who waits there holds a lock, and exit() wants it, too.
void read_commands() {
  std::string rest;
  char some[4096];
  for (ssize_t n; (n = read(0, some, sizeof some)) > 0;) {
    rest.append(some, static_cast<size_t>(n));
    for (size_t end; (end = rest.find('\n')) != std::string::npos; rest.erase(0, end + 1)) {
      const std::string line = rest.substr(0, end);
      dispatch_async(dispatch_get_main_queue(), ^{
        std::printf("poke %s\n", run(line).c_str());
        std::fflush(stdout);
      });
    }
  }
}

void list_windows() {
  static NSMutableSet<NSNumber*>* const known = [NSMutableSet set];
  for (NSWindow* const w in NSApp.windows) {
    NSNumber* const id = @(reinterpret_cast<uintptr_t>((__bridge void*)w));
    if ([known containsObject:id] || !w.visible) continue;
    [known addObject:id];
    std::fprintf(stderr, "window: %s\n", NSStringFromClass(w.class).UTF8String);
  }
}

__attribute__((constructor)) void start() {
  unsetenv("DYLD_INSERT_LIBRARIES");  // not for WebKit's processes
  if (std::getenv("DIA_LIST_WINDOWS")) {
    dispatch_async(dispatch_get_main_queue(), ^{
      [NSRunLoop.mainRunLoop addTimer:[NSTimer timerWithTimeInterval:0.05 repeats:YES block:^(NSTimer*) { list_windows(); }]
                              forMode:NSRunLoopCommonModes];
    });
    return;
  }
  [NSThread detachNewThreadWithBlock:^{ read_commands(); }];
}

}  // namespace
