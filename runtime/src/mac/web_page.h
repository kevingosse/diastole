// One package running in one WKWebView, locked down so that it can reach nothing but its own files.
//
// The preview program and the runtime's web surface both use this class, so a UI behaves the same in both. Main thread only.
#pragma once

#import <WebKit/WebKit.h>

#include <filesystem>
#include <functional>
#include <memory>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "../core/flood.h"
#include "../core/json.h"
#include "../core/package.h"

@class DiastolePageDelegate;

namespace dia::mac {

class WebPage;

// Hears from one page. Such a call may come from inside a call to the page.
class WebPageClient {
 public:
  // The page's process is there and asks for the UI's files.
  virtual void page_loading() = 0;
  // Empty if the page sent something else than a text.
  virtual void page_message(std::string text) = 0;
  // Nothing more will come from it.
  virtual void page_lost(std::string why) = 0;

 protected:
  ~WebPageClient() = default;
};

class WebPage {
 public:
  // Fills `parent`, whose own colour is seen wherever the UI has none. `init` is a script to run before the UI's own.
  WebPage(std::shared_ptr<const Package> package, NSView* parent, const std::string& init, WebPageClient& client);
  ~WebPage();
  WebPage(const WebPage&) = delete;
  WebPage& operator=(const WebPage&) = delete;

  // Ends the page's script, even if it's stuck, and takes the page off the screen. After that it's silent.
  void end();

  WKWebView* view() const { return view_; }  // nil once it has ended
  // The numbers of the processes that work for it: its own, and two that all pages of the app share. As far as anybody knows.
  std::vector<pid_t> processes() const;

  void post(std::string_view message);
  // All streams, one after the other. The page needs the layout only the first time.
  void post_streams(std::span<const float> values, const std::string& layout, std::function<void()> done);

  // Evaluates an expression where the UI can't interfere, and waits if it's a promise.
  using ScriptDone = std::function<void(const Json& value, const std::string& error)>;
  void run_script(std::string_view expression, ScriptDone done);

  // Calls back once everything the UI has done so far is ready to be on screen.
  void after_paint(std::function<void()> done);

  // Somebody waits for frames. So the page has to draw, even if other windows cover this one, and the system mustn't slow the
  // app down for that reason. Every `true` needs a `false` later. A new page begins with one, until it's painted.
  void need_frames(bool yes);

 private:
  friend struct PageCallbacks;
  bool may_navigate(WKNavigationAction* action);
  void serve(id<WKURLSchemeTask> task);
  void lost(std::string why);

  const std::shared_ptr<WebPage*> self_;  // calls that come back later hold a weak pointer to it
  const std::shared_ptr<const Package> package_;
  WebPageClient& client_;
  std::string origin_;
  DiastolePageDelegate* delegate_ = nil;
  WKWebView* view_ = nil;
  bool navigated_ = false, loading_ = false, painted_ = false, lost_ = false;
  int frames_needed_ = 0;
  id<NSObject> activity_ = nil;
  std::set<const PackageFile*> served_;
  FloodMeter requests_{500};
};

}  // namespace dia::mac
