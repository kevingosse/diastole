#include "web_page.h"

#import <Network/Network.h>
#import <objc/message.h>
#include <sys/sysctl.h>

#include <atomic>
#include <cmath>
#include <cstdlib>
#include <utility>

#include "../web_common.h"
#include "util.h"

namespace dia::mac {

// What WebKit calls. The delegate below passes everything on, as long as the page exists.
struct PageCallbacks {
  static bool may_navigate(WebPage& page, WKNavigationAction* action) { return page.may_navigate(action); }
  static void serve(WebPage& page, id<WKURLSchemeTask> task) { page.serve(task); }
  static void message(WebPage& page, std::string text) { page.client_.page_message(std::move(text)); }
  static void lost(WebPage& page, std::string why) { page.lost(std::move(why)); }
};

}  // namespace dia::mac

using dia::mac::PageCallbacks;

// A web view that behaves like a part of an app, not like a browser.
@interface DiastoleWebView : WKWebView
- (void)moveWindow;  // the UI says that the last click was on its title bar
@end

// WebKit holds on to its delegates, so the page itself can't be one.
@interface DiastolePageDelegate : NSObject <WKNavigationDelegate, WKUIDelegate, WKURLSchemeHandler, WKScriptMessageHandler>
@property(nonatomic) dia::mac::WebPage* page;  // null once it has ended
@end

@implementation DiastolePageDelegate

- (void)userContentController:(WKUserContentController*)controller didReceiveScriptMessage:(WKScriptMessage*)message {
  if ([message.name isEqual:@"diaMoveWindow"]) return [static_cast<DiastoleWebView*>(message.webView) moveWindow];
  NSString* const text = [message.body isKindOfClass:NSString.class] ? message.body : @"";
  if (_page) PageCallbacks::message(*_page, dia::mac::to_utf8(text));
}

- (void)webView:(WKWebView*)view startURLSchemeTask:(id<WKURLSchemeTask>)task {
  if (_page) PageCallbacks::serve(*_page, task);
  else [task didFailWithError:[NSError errorWithDomain:NSURLErrorDomain code:NSURLErrorCancelled userInfo:nil]];
}
- (void)webView:(WKWebView*)view stopURLSchemeTask:(id<WKURLSchemeTask>)task {
}

- (void)webView:(WKWebView*)view decidePolicyForNavigationAction:(WKNavigationAction*)action
                decisionHandler:(void (^)(WKNavigationActionPolicy))decide {
  decide(_page && PageCallbacks::may_navigate(*_page, action) ? WKNavigationActionPolicyAllow : WKNavigationActionPolicyCancel);
}
- (void)webView:(WKWebView*)view didFailProvisionalNavigation:(WKNavigation*)navigation withError:(NSError*)error {
  if (_page) PageCallbacks::lost(*_page, "the page couldn't be loaded: " + dia::mac::to_utf8(error.localizedDescription));
}
- (void)webViewWebContentProcessDidTerminate:(WKWebView*)view {
  if (_page) PageCallbacks::lost(*_page, "its process ended");
}

// Without an answer here, no window opens, and dialogs close at once. The rest is refused.
- (WKWebView*)webView:(WKWebView*)view createWebViewWithConfiguration:(WKWebViewConfiguration*)configuration
    forNavigationAction:(WKNavigationAction*)action windowFeatures:(WKWindowFeatures*)features {
  return nil;
}
- (void)webView:(WKWebView*)view requestMediaCapturePermissionForOrigin:(WKSecurityOrigin*)origin initiatedByFrame:(WKFrameInfo*)frame
                type:(WKMediaCaptureType)type decisionHandler:(void (^)(WKPermissionDecision))decide {
  decide(WKPermissionDecisionDeny);
}

@end

@implementation DiastoleWebView {
  NSEvent* _click;
}

- (void)mouseDown:(NSEvent*)event {
  _click = event;
  [super mouseDown:event];
}
- (void)moveWindow {
  NSEvent* const event = std::exchange(_click, nil);
  if (!event) return;
  if (event.clickCount == 2) {
    // What the user chose for title bars in the system's settings.
    NSString* const wish = [NSUserDefaults.standardUserDefaults stringForKey:@"AppleActionOnDoubleClick"];
    if ([wish isEqual:@"Minimize"]) [self.window miniaturize:nil];
    else if (![wish isEqual:@"None"]) [self.window zoom:nil];
  } else if (NSEvent.pressedMouseButtons & 1) {  // it may be up again by now
    [self.window performWindowDragWithEvent:event];
  }
}

// The browser's own menu (reload, look up, share ...). A UI can still show one of its own.
- (void)willOpenMenu:(NSMenu*)menu withEvent:(NSEvent*)event {
  [menu removeAllItems];
}

// Files and texts from other windows stay outside. Inside the page, things can be dragged.
- (NSDragOperation)draggingEntered:(id<NSDraggingInfo>)info {
  return info.draggingSource == self ? [super draggingEntered:info] : NSDragOperationNone;
}
- (NSDragOperation)draggingUpdated:(id<NSDraggingInfo>)info {
  return info.draggingSource == self ? [super draggingUpdated:info] : NSDragOperationNone;
}
- (BOOL)performDragOperation:(id<NSDraggingInfo>)info {
  return info.draggingSource == self && [super performDragOperation:info];
}

// On macOS it's the app's Edit menu that makes Cmd+C and the like work. Not every app has one. The page gets the key first,
// then the menu, and only what's left arrives here.
- (BOOL)performKeyEquivalent:(NSEvent*)event {
  if ([super performKeyEquivalent:event]) return YES;
  NSResponder* const focus = self.window.firstResponder;
  if (![focus isKindOfClass:NSView.class] || ![static_cast<NSView*>(focus) isDescendantOf:self]) return NO;
  if ([NSApp.mainMenu performKeyEquivalent:event]) return YES;
  const NSEventModifierFlags held =
      event.modifierFlags & (NSEventModifierFlagCommand | NSEventModifierFlagShift | NSEventModifierFlagControl | NSEventModifierFlagOption);
  NSString* const key = event.charactersIgnoringModifiers.lowercaseString;
  const bool plain = held == NSEventModifierFlagCommand;
  const SEL action = plain && [key isEqual:@"x"]   ? @selector(cut:)
                     : plain && [key isEqual:@"c"] ? @selector(copy:)
                     : plain && [key isEqual:@"v"] ? @selector(paste:)
                     : plain && [key isEqual:@"a"] ? @selector(selectAll:)
                                                   : nil;
  if (action) return [NSApp sendAction:action to:self from:self];
  if (![key isEqual:@"z"] || !(held & NSEventModifierFlagCommand)) return NO;
  if (held & NSEventModifierFlagShift) [self.undoManager redo];
  else [self.undoManager undo];
  return YES;
}

@end

namespace dia::mac {

namespace {

// Things that WebKit can do but doesn't document. Each has a documented way that's nearly as good, for the day it's gone, and
// for apps in the Mac App Store, where such calls aren't allowed (DIA_PUBLIC_API_ONLY).
bool has(id object, const char* selector) {
#ifdef DIA_PUBLIC_API_ONLY
  return false;
#else
  return [object respondsToSelector:sel_registerName(selector)];
#endif
}
template <class Result, class... Arguments>
Result call(id object, const char* selector, Arguments... arguments) {
  return reinterpret_cast<Result (*)(id, SEL, Arguments...)>(objc_msgSend)(object, sel_registerName(selector), arguments...);
}

double milliseconds() { return static_cast<double>(clock_gettime_nsec_np(CLOCK_UPTIME_RAW)) / 1e6; }

// Switches that WebKit has for its developers. It connects to the host of a link before anybody is asked whether the page may go
// there, and not even through the proxy. Asking for a picture of the screen would end the app. And macOS 15 knows more CSS than
// it admits. A UI that wants to read the clipboard would open a menu and wait for an answer.
constexpr const char* kOff[] = {"LinkPreconnect", "LinkPreconnectEarlyHintsEnabled", "LinkPrefetchEnabled", "LinkDNSPrefetchEnabled", "DNSPrefetchingEnabled",
                                "SpeculationRulesPrefetchEnabled", "HyperlinkAuditingEnabled", "PeerConnectionEnabled", "WebTransportEnabled",
                                "MediaDevicesEnabled", "ScreenCaptureEnabled", "DOMPasteAccessRequestsEnabled",
                                "PreferPageRenderingUpdatesNear60FPSEnabled"};  // a screen with 120 Hz gets 120 frames
constexpr const char* kOn[] = {"CSSFieldSizingEnabled", "CSSScrollbarColorEnabled", "CSSTextWrapPrettyEnabled", "CSSContrastColorEnabled",
                               "CSSProgressFunctionEnabled"};

// Who draws the pages? Every page is a new process, and in a virtual Mac the first work that a process gives to the graphics
// card takes over half a second, in which the whole screen stands still. The same goes for its first canvas. The processor is
// done at once.
bool draws_with_graphics_card() {
  static const bool yes = [] {
    if (const char* const wish = std::getenv("DIASTOLE_DRAWING")) return std::string_view(wish) == "gpu";  // for tests
    int is_virtual = 0;
    size_t size = sizeof is_virtual;
    sysctlbyname("kern.hv_vmm_present", &is_virtual, &size, nullptr, 0);
    return !is_virtual;
  }();
  return yes;
}

void set_switches(WKPreferences* preferences) {
  if (!has(WKPreferences.class, "_features") || !has(preferences, "_setEnabled:forFeature:")) return;
  NSMutableDictionary<NSString*, NSNumber*>* const wanted = [NSMutableDictionary dictionary];
  for (const char* name : kOff) wanted[@(name)] = @NO;
  for (const char* name : kOn) wanted[@(name)] = @YES;
  if (!draws_with_graphics_card()) wanted[@"AcceleratedDrawingEnabled"] = wanted[@"CanvasUsesAcceleratedDrawing"] = @NO;
  for (id feature in call<NSArray*>(WKPreferences.class, "_features"))
    if (NSNumber* const on = wanted[[feature valueForKey:@"key"]]) call<void>(preferences, "_setEnabled:forFeature:", on.boolValue, feature);
}

WKContentWorld* own_world() { return [WKContentWorld worldWithName:@"diastole"]; }

WKWebViewConfiguration* locked_down(DiastolePageDelegate* delegate, const std::string& init) {
  WKWebViewConfiguration* const c = [[WKWebViewConfiguration alloc] init];
  // Nothing a page stores outlives it. And because no two pages share such a store, each has a process of its own.
  c.websiteDataStore = [WKWebsiteDataStore nonPersistentDataStore];
  // The page's own rules already keep it off the network. This is the second fence: whatever gets past them ends up at a
  // port of this computer where nobody listens.
  const nw_endpoint_t nowhere = nw_endpoint_create_host("127.0.0.1", "9");
  c.websiteDataStore.proxyConfigurations = @[ nw_proxy_config_create_socksv5(nowhere) ];

  [c setURLSchemeHandler:delegate forURLScheme:@"dia"];
  WKUserContentController* const content = c.userContentController;
  [content addScriptMessageHandler:delegate name:@"dia"];
  [content addUserScript:[[WKUserScript alloc] initWithSource:to_ns(kWebBootstrap) injectionTime:WKUserScriptInjectionTimeAtDocumentStart
                                             forMainFrameOnly:NO]];
  NSString* const drag = to_ns("const __diaMoveWindow = clicks => webkit.messageHandlers.diaMoveWindow.postMessage(clicks);\n" + std::string(kWebDragRegions));
  [content addScriptMessageHandler:delegate contentWorld:own_world() name:@"diaMoveWindow"];
  [content addUserScript:[[WKUserScript alloc] initWithSource:drag injectionTime:WKUserScriptInjectionTimeAtDocumentStart
                                             forMainFrameOnly:YES inContentWorld:own_world()]];
  if (!init.empty())
    [content addUserScript:[[WKUserScript alloc] initWithSource:to_ns(init) injectionTime:WKUserScriptInjectionTimeAtDocumentStart
                                               forMainFrameOnly:YES]];

  WKPreferences* const p = c.preferences;
  p.javaScriptCanOpenWindowsAutomatically = NO;
  p.elementFullscreenEnabled = NO;
  p.tabFocusesLinks = YES;  // the Tab key reaches buttons, like on every other system
  p.inactiveSchedulingPolicy = WKInactiveSchedulingPolicyNone;  // or a UI that sleeps couldn't answer
  set_switches(p);
  c.allowsAirPlayForMediaPlayback = NO;
  c.upgradeKnownHostsToHTTPS = NO;
  if (@available(macOS 15.0, *)) c.writingToolsBehavior = NSWritingToolsBehaviorNone;
  return c;
}

}  // namespace

WebPage::WebPage(std::shared_ptr<const Package> package, NSView* parent, const std::string& init, WebPageClient& client)
    : self_(std::make_shared<WebPage*>(this)), package_(std::move(package)), client_(client) {
  static std::atomic<unsigned> counter{0};
  origin_ = "dia://ui" + std::to_string(++counter);
  delegate_ = [[DiastolePageDelegate alloc] init];
  delegate_.page = this;

  view_ = [[DiastoleWebView alloc] initWithFrame:parent.bounds configuration:locked_down(delegate_, init)];
  view_.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
  view_.navigationDelegate = delegate_;
  view_.UIDelegate = delegate_;
  view_.allowsLinkPreview = NO;
  view_.allowsMagnification = NO;
  view_.allowsBackForwardNavigationGestures = NO;
  // Where the UI has no colour, the parent's shows. Without this it would be white.
  if (has(view_, "_setDrawsBackground:")) call<void>(view_, "_setDrawsBackground:", NO);
  view_.underPageBackgroundColor = NSColor.clearColor;
  need_frames(true);
  [parent addSubview:view_];
  [view_ loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:to_ns(origin_ + "/web/index.html")]]];
}

WebPage::~WebPage() { end(); }

void WebPage::end() {
  lost_ = true;
  if (activity_) [NSProcessInfo.processInfo endActivity:std::exchange(activity_, nil)];
  if (!view_) return;
  delegate_.page = nullptr;
  WKWebView* const view = std::exchange(view_, nil);
  view.navigationDelegate = nil;
  view.UIDelegate = nil;
  [view.configuration.userContentController removeAllScriptMessageHandlers];
  [view stopLoading];
  // A script that's stuck would go on for a while after its view is gone: WebKit gives it some seconds.
  if (has(view, "_killWebContentProcessAndResetState")) call<void>(view, "_killWebContentProcessAndResetState");
  [view removeFromSuperview];
}

std::vector<pid_t> WebPage::processes() const {
  std::vector<pid_t> ids;
  const auto add = [&](id object, const char* selector) {
    if (const pid_t id = has(object, selector) ? call<pid_t>(object, selector) : 0) ids.push_back(id);
  };
  if (!view_) return ids;
  add(view_, "_webProcessIdentifier");
  add(view_, "_gpuProcessIdentifier");
  // It has moved around between versions.
  add(view_.configuration.websiteDataStore, "_networkProcessIdentifier");
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
  add(view_.configuration.processPool, "_networkProcessIdentifier");
#pragma clang diagnostic pop
  return ids;
}

void WebPage::lost(std::string why) {
  if (std::exchange(lost_, true)) return;
  client_.page_lost(std::move(why));
}

// Only the first navigation is ours. Later ones, reloads included, come from the page.
bool WebPage::may_navigate(WKNavigationAction* action) {
  const bool allow = !navigated_ && action.targetFrame.isMainFrame && to_utf8(action.request.URL.absoluteString) == origin_ + "/web/index.html";
  if (allow) navigated_ = true;
  return allow;
}

void WebPage::serve(id<WKURLSchemeTask> task) {
  NSURL* const url = task.request.URL;
  const std::string address = to_utf8(url.absoluteString);
  const bool own = address.starts_with(origin_ + "/");
  const PackageFile* const file = own ? web_file(*package_, std::string_view(address).substr(origin_.size())) : nullptr;
  const bool is_new = file && served_.insert(file).second;
  if (lost_ || (!is_new && requests_.add(0, milliseconds()))) {
    [task didFailWithError:[NSError errorWithDomain:NSURLErrorDomain code:NSURLErrorCancelled userInfo:nil]];
    return lost("it requested files in an endless loop");  // which would keep this thread busy
  }

  NSMutableDictionary<NSString*, NSString*>* const headers = [NSMutableDictionary dictionary];
  for (const WebHeader& h : kWebHeaders) headers[@(h.name)] = @(h.value);
  std::string_view bytes;
  int status = own ? 404 : 403;
  if (file) {
    status = 200;
    bytes = file->bytes;
    headers[@"Content-Type"] = to_ns(content_type(*file));
    headers[@"Accept-Ranges"] = @"bytes";
    // Sound and video only play if they can be loaded in parts.
    unsigned long long first = 0, last = 0;
    NSString* const range = [task.request valueForHTTPHeaderField:@"Range"];
    const int given = range ? sscanf(range.UTF8String, "bytes=%llu-%llu", &first, &last) : 0;
    if (given >= 1 && first < bytes.size()) {
      if (given == 1 || last >= bytes.size()) last = bytes.size() - 1;
      if (last >= first) {
        status = 206;
        headers[@"Content-Range"] = [NSString stringWithFormat:@"bytes %llu-%llu/%zu", first, last, bytes.size()];
        bytes = bytes.substr(first, last - first + 1);
      }
    }
  }
  headers[@"Content-Length"] = [NSString stringWithFormat:@"%zu", bytes.size()];
  [task didReceiveResponse:[[NSHTTPURLResponse alloc] initWithURL:url statusCode:status HTTPVersion:@"HTTP/1.1" headerFields:headers]];
  if (!bytes.empty()) [task didReceiveData:[NSData dataWithBytes:bytes.data() length:bytes.size()]];
  [task didFinish];
  if (!std::exchange(loading_, true)) client_.page_loading();
}

void WebPage::post(std::string_view message) {
  if (lost_) return;
  [view_ callAsyncJavaScript:@"__diaReceive(text)"
                   arguments:@{@"text" : to_ns(message)}
                     inFrame:nil
              inContentWorld:WKContentWorld.pageWorld
           completionHandler:nil];
}

void WebPage::post_streams(std::span<const float> values, const std::string& layout, std::function<void()> done) {
  if (lost_) return;
  NSData* const bytes = [NSData dataWithBytes:values.data() length:values.size_bytes()];
  [view_ callAsyncJavaScript:@"__diaStreams(numbers, layout)"
                   arguments:@{@"numbers" : [bytes base64EncodedStringWithOptions:0], @"layout" : to_ns(layout)}
                     inFrame:nil
              inContentWorld:WKContentWorld.pageWorld
           completionHandler:^(id, NSError*) {
             done();
           }];
}

void WebPage::run_script(std::string_view expression, ScriptDone done) {
  if (lost_) return;
  // As text, so that everything arrives in the same form as on Windows.
  const std::string script = "return JSON.stringify(await (" + std::string(expression) + "))";
  [view_ callAsyncJavaScript:to_ns(script)
                   arguments:nil
                     inFrame:nil
              inContentWorld:own_world()
           completionHandler:^(id result, NSError* error) {
             Json value;
             if (error) {
               NSString* const why = error.userInfo[@"WKJavaScriptExceptionMessage"] ?: error.localizedDescription;
               return done(value, to_utf8(why));
             }
             if ([result isKindOfClass:NSString.class]) parse_json(to_utf8(result), value);
             done(value, "");
           }];
}

void WebPage::need_frames(bool yes) {
  const bool before = frames_needed_;
  frames_needed_ += yes ? 1 : -1;
  const bool now = frames_needed_;
  if (now == before || !view_) return;
  if (now) activity_ = [NSProcessInfo.processInfo beginActivityWithOptions:NSActivityUserInitiatedAllowingIdleSystemSleep reason:@"its UI has to draw"];
  else if (activity_) [NSProcessInfo.processInfo endActivity:std::exchange(activity_, nil)];
  if (!has(view_, "_setWindowOcclusionDetectionEnabled:")) return;
  call<void>(view_, "_setWindowOcclusionDetectionEnabled:", now ? NO : YES);
  [view_ viewDidUnhide];  // so that WebKit looks again
}

void WebPage::after_paint(std::function<void()> done) {
  if (lost_) return;
  need_frames(true);
  const bool is_new = !std::exchange(painted_, true);
  const auto painted = [this, is_new, done = std::move(done)] {
    if (is_new) need_frames(false);  // the one from the beginning
    need_frames(false);
    done();
  };
  // First the page draws, then WebKit hands the result to the system. If the window is minimized, a page doesn't draw, and
  // nobody could see the difference. But a page that was only just woken up may not know yet that it's visible.
  const bool visible = !view_.hiddenOrHasHiddenAncestor && view_.window.visible;
  // While the graphics card is busy with the first work of a new process, the page goes on. It only has to wait for the card
  // after six frames, and until then it can have holes on the screen.
  const int frames = is_new && draws_with_graphics_card() ? 8 : 2;
  run_script("new Promise(done => { if (document.hidden && !" + std::string(visible ? "true" : "false") + ") return done(); let frames = " + std::to_string(frames) +
                 "; setTimeout(done, 2500); requestAnimationFrame(function next() { --frames ? requestAnimationFrame(next) : done(); }); })",
             [this, weak = std::weak_ptr(self_), painted](const Json&, const std::string& error) {
               if (!error.empty() || !weak.lock() || lost_) return;
               if (!has(view_, "_doAfterNextPresentationUpdate:")) return painted();
               void (^const block)(void) = ^{
                 if (weak.lock() && !lost_) painted();
               };
               call<void>(view_, "_doAfterNextPresentationUpdate:", block);
             });
}

}  // namespace dia::mac
