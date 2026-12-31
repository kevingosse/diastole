// The music player on macOS: a window, a view and an event handler. The options are the same as in main.cpp.
//
//   diastole-player [--ui <package>] [--fresh] [--background] [--paused] [--data <folder>] [--id <app id>]
//
//   --background  for tests: the window is there and gets drawn, but nobody sees it, and it never gets the focus

#import <Cocoa/Cocoa.h>

#include <chrono>
#include <cstdio>
#include <memory>
#include <string>

#include "diastole.h"
#include "player.h"

extern const char kContract[];  // the compiler of app.host.ts wrote it, the build put it into the program

namespace {

constexpr int kWidth = 1200, kHeight = 800;

struct Options {
  std::string ui, data, backend, id = "com.example.player";
  bool fresh = false, background = false, paused = false;
};

struct App {
  Options options;
  dia_view* view = nullptr;
  std::unique_ptr<Player> player;
  NSTimer* ticker = nil;
  std::chrono::steady_clock::time_point last_tick;
} g_app;

std::string default_ui() {
  NSString* const folder = NSBundle.mainBundle.executablePath.stringByDeletingLastPathComponent;
  return [folder stringByAppendingPathComponent:@"player.dia"].UTF8String;
}

// About 60 times a second while something moves, and never while nothing does.
void start_moving() {
  if (g_app.ticker) return;
  g_app.last_tick = std::chrono::steady_clock::now();
  g_app.ticker = [NSTimer timerWithTimeInterval:1 / 60.0 repeats:YES block:^(NSTimer* timer) {
    const auto now = std::chrono::steady_clock::now();
    const double passed = std::chrono::duration<double>(now - g_app.last_tick).count();
    g_app.last_tick = now;
    if (g_app.player->advance(passed)) return;
    [timer invalidate];
    g_app.ticker = nil;
  }];
  [NSRunLoop.mainRunLoop addTimer:g_app.ticker forMode:NSRunLoopCommonModes];  // also while the user drags the window
}

void on_event(void*, dia_view*, const dia_event* e) {
  switch (e->type) {
    case DIA_EVENT_CALL:
      g_app.player->run(e->name, e->json);
      if (g_app.player->is_playing()) start_moving();
      break;
    case DIA_EVENT_SWAPPED: std::printf("swapped %s %s\n", e->name, e->json); break;
    case DIA_EVENT_REJECTED: std::printf("rejected %s %s\n", e->name, e->json); break;
    case DIA_EVENT_ROLLED_BACK: std::printf("rolled back %s %s\n", e->name, e->json); break;
    case DIA_EVENT_LOG: std::printf("%s %s\n", e->name, e->json); break;
  }
  std::fflush(stdout);
}

bool open_view(NSView* parent) {
  const std::string ui = g_app.options.ui.empty() ? default_ui() : g_app.options.ui;
  dia_config config{};
  config.struct_size = sizeof config;
  config.flags = DIA_ALLOW_PUSH | (g_app.options.fresh ? DIA_FRESH_START : 0u);
  config.app_id = g_app.options.id.c_str();
  config.contract = kContract;
  config.builtin_ui = ui.c_str();
  config.data_dir = g_app.options.data.empty() ? nullptr : g_app.options.data.c_str();
  config.parent = (__bridge void*)parent;
  config.background = 0x101014;
  config.backend = g_app.options.backend == "engine" ? DIA_BACKEND_ENGINE : g_app.options.backend == "web" ? DIA_BACKEND_WEB : DIA_BACKEND_AUTO;
  config.on_event = on_event;
  g_app.view = dia_open(&config);
  if (!g_app.view) return false;
  g_app.player = std::make_unique<Player>(!g_app.options.paused);
  g_app.player->connect(g_app.view);
  if (g_app.player->is_playing()) start_moving();
  return true;
}

Options read_options(int count, char** args) {
  Options o;
  for (int i = 1; i < count; ++i) {
    const std::string name = args[i];
    if (name == "--fresh") o.fresh = true;
    if (name == "--background") o.background = true;
    if (name == "--paused") o.paused = true;
    if (name == "--ui" && i + 1 < count) o.ui = args[++i];
    if (name == "--data" && i + 1 < count) o.data = args[++i];
    if (name == "--id" && i + 1 < count) o.id = args[++i];
    if (name == "--backend" && i + 1 < count) o.backend = args[++i];
  }
  return o;
}

// Without an Edit menu, macOS has no Cmd+C and Cmd+V.
NSMenu* make_menu() {
  NSMenu* const bar = [[NSMenu alloc] init];
  const auto add_menu = [&](NSString* title) {
    NSMenu* const menu = [[NSMenu alloc] initWithTitle:title];
    [bar addItemWithTitle:title action:nil keyEquivalent:@""].submenu = menu;
    return menu;
  };
  [add_menu(@"Player") addItemWithTitle:@"Quit" action:@selector(terminate:) keyEquivalent:@"q"];
  NSMenu* const edit = add_menu(@"Edit");
  [edit addItemWithTitle:@"Undo" action:@selector(undo:) keyEquivalent:@"z"];
  [edit addItemWithTitle:@"Redo" action:@selector(redo:) keyEquivalent:@"Z"];
  [edit addItemWithTitle:@"Cut" action:@selector(cut:) keyEquivalent:@"x"];
  [edit addItemWithTitle:@"Copy" action:@selector(copy:) keyEquivalent:@"c"];
  [edit addItemWithTitle:@"Paste" action:@selector(paste:) keyEquivalent:@"v"];
  [edit addItemWithTitle:@"Select All" action:@selector(selectAll:) keyEquivalent:@"a"];
  return bar;
}

}  // namespace

@interface PlayerWindow : NSWindow <NSWindowDelegate>
@end

@implementation PlayerWindow
- (BOOL)canBecomeKeyWindow {
  return !g_app.options.background;
}
// Nobody sees it in the background, and still it has to be drawn.
- (NSWindowOcclusionState)occlusionState {
  return g_app.options.background ? NSWindowOcclusionStateVisible : super.occlusionState;
}
- (void)windowDidResize:(NSNotification*)event {
  const NSSize size = self.contentView.bounds.size;
  dia_set_bounds(g_app.view, 0, 0, static_cast<int>(size.width), static_cast<int>(size.height));
}
// A minimized window needs no pictures. The view doesn't notice that by itself.
- (void)windowDidMiniaturize:(NSNotification*)event {
  dia_set_visible(g_app.view, 0);
}
- (void)windowDidDeminiaturize:(NSNotification*)event {
  dia_set_visible(g_app.view, 1);
}
- (void)windowWillClose:(NSNotification*)event {
  [g_app.ticker invalidate];
  dia_close(g_app.view);
  g_app.view = nullptr;
  [NSApp stop:nil];
  // It only stops after the next event.
  [NSApp postEvent:[NSEvent otherEventWithType:NSEventTypeApplicationDefined location:NSZeroPoint modifierFlags:0 timestamp:0 windowNumber:0
                                       context:nil subtype:0 data1:0 data2:0]
           atStart:YES];
}
@end

int main(int count, char** args) {
  @autoreleasepool {
    g_app.options = read_options(count, args);
    const bool background = g_app.options.background;
    [NSApplication sharedApplication];
    [NSApp setActivationPolicy:background ? NSApplicationActivationPolicyAccessory : NSApplicationActivationPolicyRegular];
    NSApp.mainMenu = make_menu();

    PlayerWindow* const window = [[PlayerWindow alloc]
        initWithContentRect:NSMakeRect(0, 0, kWidth, kHeight)
                  styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable | NSWindowStyleMaskMiniaturizable | NSWindowStyleMaskResizable
                    backing:NSBackingStoreBuffered
                      defer:NO];
    window.releasedWhenClosed = NO;
    window.title = @"Diastole Player";
    window.backgroundColor = [NSColor colorWithSRGBRed:0x10 / 255.0 green:0x10 / 255.0 blue:0x14 / 255.0 alpha:1];
    window.delegate = window;
    if (!open_view(window.contentView)) {
      std::fprintf(stderr, "%s\n", dia_last_error());
      return 1;
    }
    if (background) {
      // Under the picture of the desktop. Outside of all screens it wouldn't be drawn.
      window.level = CGWindowLevelForKey(kCGDesktopWindowLevelKey) - 1;
      window.ignoresMouseEvents = YES;
      [window orderBack:nil];
    } else {
      [window center];
      [window makeKeyAndOrderFront:nil];
      [NSApp activate];
      dia_focus(g_app.view);
    }
    [NSApp run];
  }
  return 0;
}
