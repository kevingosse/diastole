// One package running in one WebKitWebView (WebKitGTK 6.0, for GTK 4), locked down so that it can reach nothing but its own
// files.
//
// The preview program and the runtime's web surface both use this class, so a UI behaves the same in both.
#pragma once

#include <webkit/webkit.h>

#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>

#include "../core/flood.h"
#include "../core/json.h"
#include "../core/package.h"
#include "util.h"

namespace dia::gtk {

// What all pages of this process share: the way to their files, and a network that leads nowhere. Every page still gets a
// process of its own. Use it, and everything else in this file, from GTK's thread.
class Browser {
 public:
  // There is one as long as somebody holds it.
  static std::shared_ptr<Browser> get();

  WebKitWebContext* context() const { return context_.get(); }
  WebKitNetworkSession* session() const { return session_.get(); }

  // How long a new page may take until it loads, in ms. The first one also waits for WebKit's network process.
  double patience() const { return has_worked_ ? 5000 : 30000; }
  void works() { has_worked_ = true; }  // a page has loaded

  // GTK's pixels per CSS pixel: more than one if the user wants larger text.
  double zoom() const;

 private:
  Browser();

  Ref<WebKitWebContext> context_;
  Ref<WebKitNetworkSession> session_;
  bool has_worked_ = false;
};

class WebPageClient {
 public:
  // The page's process runs and has asked for its first file. Its script runs soon.
  virtual void page_loading() = 0;
  // Text the page sent. It can be anything, and it's empty if it wasn't text.
  virtual void page_message(std::string text) = 0;
  // The page's process is gone, or it couldn't be started.
  virtual void page_lost(std::string why) = 0;

 protected:
  ~WebPageClient() = default;
};

class WebPage {
 public:
  struct Options {
    uint32_t background = 0;  // 0xRRGGBB, until the page paints
    std::string init;         // extra script that runs before the page's own
  };

  // Loads web/index.html of the package, once the message loop runs. Nothing is called on the client before this returns.
  WebPage(std::shared_ptr<Browser> browser, std::shared_ptr<const Package> package, Options options, WebPageClient& client);
  // Ends the page, even if its script is stuck. Don't call it from inside a client method.
  ~WebPage();
  WebPage(const WebPage&) = delete;
  WebPage& operator=(const WebPage&) = delete;

  // Put it into a window. This object keeps it alive.
  GtkWidget* widget() const { return GTK_WIDGET(view_.get()); }

  // Ends the page's process, also while this object is still needed. Nothing below does anything after that.
  void end();

  // Sends text to the page's __diaReceive().
  void post(std::string_view text);
  // Sends numbers to the page's __diaStreams(). The layout, a JSON text, goes along the first time only. `done` comes when
  // the page has them: before that, more of them would only pile up.
  void post_streams(std::span<const float> values, const std::string* layout, std::function<void()> done);

  // Runs a script of ours in a world of its own: it sees the page's document, but none of the page's script, and no
  // function the page has replaced. It's an expression, and promises are waited for. `done` gets the value, or an error
  // text. It isn't called if the page goes away.
  using ScriptDone = std::function<void(const Json& value, std::string error)>;
  void run_script(std::string_view expression, ScriptDone done);
  // The body of an async function, in the page's own world. A mistake in its grammar is an error, too.
  void run_in_page(const std::string& body, ScriptDone done);
  // A whole script in the page's own world. The value is that of its last statement.
  void run_program(const std::string& script, ScriptDone done);

  // Calls back once a frame that shows everything the page has done so far had time to reach the screen. Never calls if
  // the page's script is stuck.
  void after_paint(std::function<void()> done);

  // Writes a PNG of the page as it is on the screen. An empty error means it worked.
  void capture(std::filesystem::path file, std::function<void(std::string error)> done);

 private:
  void configure();
  void change_input();
  void serve(WebKitURISchemeRequest* request);
  bool decide(WebKitPolicyDecision* decision, WebKitPolicyDecisionType type);
  void title_bar_pressed(int clicks);
  void mouse_moved();
  void drop_enters(GdkDrop* drop);
  void lost(std::string why);
  Ref<GdkTexture> picture() const;
  void call(const std::string& function, GVariant* arguments, const char* world, ScriptDone done);
  struct Waiting;
  static void answer(GObject* view, GAsyncResult* result, gpointer waiting);

  static void on_request(WebKitURISchemeRequest* request, gpointer);
  friend class Browser;

  // Answers from WebKit can arrive after the page is gone. They hold a weak reference to this.
  std::shared_ptr<WebPage*> self_;

  const std::shared_ptr<Browser> browser_;
  const std::shared_ptr<const Package> package_;
  const Options options_;
  WebPageClient& client_;

  std::string start_;  // like dia://ui7/web/index.html
  Ref<WebKitWebView> view_;
  Ref<WebKitUserContentManager> content_;
  // These belong to the view.
  GtkEventController* motion_ = nullptr;
  GtkEventController* drops_ = nullptr;
  GtkEventController* drop_target_ = nullptr;  // WebKit's
  gulong webkit_accepts_ = 0;                  // its handler that takes every drop
  bool takes_drops_ = true;
  std::optional<GdkRectangle> title_bar_press_;  // where the button went down
  bool navigated_ = false;
  bool loading_ = false;
  bool lost_ = false;
  std::set<const PackageFile*> served_;
  FloodMeter requests_{500};  // those for something else than a file it hasn't had yet
};

}  // namespace dia::gtk
