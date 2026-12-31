// One package running in one WebView2, locked down so that it can reach nothing but its own files.
//
// The preview driver and the runtime's web surface both use this class, so a UI behaves the same in both.
#pragma once

#include "browser_folder.h"
#include "util.h"

#include <WebView2.h>
#include <wrl/client.h>

#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "../core/flood.h"
#include "../core/json.h"
#include "../core/package.h"

namespace dia::win {

using Microsoft::WRL::ComPtr;

// The browser behind the pages. Its processes are expensive, so all pages of a process share one.
// Use it, and everything else in this file, from one thread that runs a message loop.
class WebEnvironment : public std::enable_shared_from_this<WebEnvironment> {
 public:
  using Ready = std::function<void(HRESULT)>;

  // Why there can't be any web views on this PC, empty if they work. Windows 11 comes with the runtime, but it can be removed.
  static std::string problem();

  // Starts the browser. The folder must not be shared between apps, but instances of one app share a browser through it.
  static std::shared_ptr<WebEnvironment> start(std::shared_ptr<BrowserFolder> folder);

  // Calls back when the browser is there, at once if it already is.
  void when_ready(Ready ready);

  // Null until ready.
  ICoreWebView2Environment13* get() const { return environment_.Get(); }

  // True once the browser is gone: it failed, or it had no page for a while. It takes a new environment to get one back.
  bool ended() const { return ended_; }

  // How long a new page may take until it loads, in ms. While the browser itself is starting that is much longer: on a
  // busy PC it takes seconds, and ending it for that would only make things worse.
  double patience() const { return has_worked_ ? 5000 : 30000; }

  // Ends the browser and all its pages, for when it hangs. Another one can be started right away.
  void kill();

  // Ids of the browser's processes, all kinds.
  std::vector<DWORD> process_ids() const;

 private:
  friend class WebPage;
  explicit WebEnvironment(std::shared_ptr<BrowserFolder> folder) : folder_(std::move(folder)) {}
  void launch();
  void finish(HRESULT hr);
  void works(ICoreWebView2& page);

  const std::shared_ptr<BrowserFolder> folder_;
  bool has_worked_ = false;  // there has been a page
  ComPtr<ICoreWebView2Environment13> environment_;
  std::optional<HRESULT> result_;
  bool ended_ = false;
  std::vector<Ready> waiting_;
};

class WebPageClient {
 public:
  // The page has been requested. Its script runs soon.
  virtual void page_loading() = 0;
  // Text the page sent. It can be anything.
  virtual void page_message(std::string text) = 0;
  // The page's process is gone, or it couldn't be started. `browser` is true if every page is affected.
  virtual void page_lost(bool browser, std::string why) = 0;
  // A key that isn't plain text went to the page. Return true to keep it from the page. Works while the page is stuck.
  // `repeat`: the key was down already.
  virtual bool page_key(UINT virtual_key, bool down, bool repeat) = 0;
  // The keyboard focus moved into the page, or out of it.
  virtual void page_focus(bool has_focus) = 0;

 protected:
  ~WebPageClient() = default;
};

class WebPage {
 public:
  struct Options {
    HWND parent = nullptr;     // must live as long as the page
    RECT bounds{};             // inside the parent, physical pixels
    uint32_t background = 0;   // 0xRRGGBB, until the page paints
    double scale = 0;          // 0: whatever the monitor says
    std::string init;          // extra script that runs before the page's own
  };

  // Loads web/index.html of the package. Nothing is called on the client before this returns.
  WebPage(std::shared_ptr<WebEnvironment> environment, std::shared_ptr<const Package> package, Options options,
          WebPageClient& client);
  // Ends the page, even if its script is stuck. Don't call it from inside a client method.
  ~WebPage();
  WebPage(const WebPage&) = delete;
  WebPage& operator=(const WebPage&) = delete;

  // Ends the page's process, also while this object is still needed. Nothing below does anything after that.
  void end();

  // Sends text to the page's chrome.webview "message" listeners.
  void post(std::string_view text);
  // Gives the page read access to shared memory, with a description of what is where.
  bool post_buffer(ICoreWebView2SharedBuffer* buffer, std::string_view description_json);

  void set_bounds(const RECT& bounds);
  // A window around the page moved. Without this, lists and other popups open where the page was before.
  void window_moved();
  // A hidden page doesn't paint, its timers slow down to one per second, and it gives up most of its memory.
  void set_visible(bool visible);
  void focus();
  double scale() const;

  // A DevTools protocol call. `done` gets the result or the error, both as JSON. It isn't called if the page goes away.
  using DevToolsDone = std::function<void(bool ok, std::string json)>;
  void devtools(const char* method, std::string_view params_json, DevToolsDone done);

  // Runs a script of ours in a world of its own: it sees the page's document, but none of the page's script, and no
  // function the page has replaced. `done` gets the value, or an error text. Only after the page has said something.
  using ScriptDone = std::function<void(const Json& value, std::string error)>;
  void run_script(std::string_view expression, ScriptDone done);

  // Calls back once the browser process has answered. It does that even if the page's script is stuck.
  void ask_browser(std::function<void()> done);

  // Calls back once a frame that shows everything the page has done so far had time to reach the screen. Never calls if
  // the page's script is stuck.
  void after_paint(std::function<void()> done);

  // Writes a PNG of the page, or of a part of it in CSS pixels. An empty error means it worked.
  struct Clip {
    double x, y, width, height;
  };
  void capture(std::filesystem::path file, std::optional<Clip> clip, std::function<void(std::string error)> done);

  // Finds the process that runs this page's script. 0 if there is none.
  void find_process(std::function<void(DWORD pid)> done);

 private:
  void create_controller();
  HRESULT controller_ready(HRESULT hr, ICoreWebView2Controller* controller);
  bool configure();
  void load();
  HRESULT serve(ICoreWebView2WebResourceRequestedEventArgs* args);
  void lost(bool browser, std::string why);

  // Callbacks from WebView2 can arrive after the page is gone. They hold a weak reference to this.
  std::shared_ptr<WebPage*> self_;

  std::shared_ptr<WebEnvironment> environment_;
  std::shared_ptr<const Package> package_;
  Options options_;
  WebPageClient& client_;

  std::wstring origin_;  // like https://dia7-1a2b.invalid
  bool visible_ = true;
  bool navigated_ = false;
  bool lost_ = false;
  std::set<const PackageFile*> served_;
  FloodMeter requests_{500};  // those for something else than a file it hasn't had yet
  double script_world_ = 0;  // DevTools' number for it, 0 until it's needed
  ComPtr<ICoreWebView2Controller4> controller_;
  ComPtr<ICoreWebView2_22> view_;
};

}  // namespace dia::win
