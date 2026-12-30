#include "web_page.h"

#include <WebView2EnvironmentOptions.h>
#include <shlwapi.h>
#include <wrl/event.h>
#include <wrl/implements.h>

#include <algorithm>
#include <atomic>

namespace dia::win {

using Microsoft::WRL::Callback;

namespace {

// The page's own rules (CSP, blocked requests) already keep it off the network. These switches are the second fence:
// no host name resolves at all, and the browser doesn't talk to its vendor either.
constexpr wchar_t kBrowserArguments[] =
    L"--host-resolver-rules=\"MAP * ~NOTFOUND\""
    L" --force-webrtc-ip-handling-policy=disable_non_proxied_udp"
    L" --disable-background-networking"
    L" --disable-component-update"
    L" --disable-domain-reliability"
    L" --disable-sync"
    L" --no-pings"
    L" --no-first-run";

// 'sandbox' switches off dialogs, printing, popups and downloads. Forms may fire their submit event, but not send.
constexpr wchar_t kSecurityHeaders[] =
    L"Content-Security-Policy: default-src 'none'; script-src 'self'; style-src 'self' 'unsafe-inline'; "
    L"img-src 'self' data: blob:; font-src 'self' data:; media-src 'self' data: blob:; connect-src 'self'; "
    L"worker-src 'none'; frame-src 'none'; object-src 'none'; base-uri 'none'; form-action 'none'; "
    L"sandbox allow-scripts allow-same-origin allow-forms\r\n"
    // Everything a browser can switch off, except what stays inside the view, like sound.
    L"Permissions-Policy: accelerometer=(), bluetooth=(), camera=(), captured-surface-control=(), clipboard-read=(), "
    L"compute-pressure=(), deferred-fetch=(), deferred-fetch-minimal=(), digital-credentials-create=(), "
    L"digital-credentials-get=(), display-capture=(), encrypted-media=(), fullscreen=(), geolocation=(), gyroscope=(), "
    L"hid=(), identity-credentials-get=(), idle-detection=(), language-detector=(), local-fonts=(), local-network=(), "
    L"local-network-access=(), loopback-network=(), magnetometer=(), microphone=(), midi=(), "
    L"on-device-speech-recognition=(), otp-credentials=(), payment=(), picture-in-picture=(), "
    L"private-state-token-issuance=(), private-state-token-redemption=(), publickey-credentials-create=(), "
    L"publickey-credentials-get=(), screen-wake-lock=(), serial=(), speaker-selection=(), storage-access=(), "
    L"summarizer=(), translator=(), usb=(), web-app-installation=(), window-management=(), xr-spatial-tracking=()\r\n"
    L"X-Content-Type-Options: nosniff\r\n"
    L"X-DNS-Prefetch-Control: off\r\n"
    L"Referrer-Policy: no-referrer\r\n"
    L"Cache-Control: no-store\r\n";

// Runs before anything else in every document. It removes what no header covers: network access without a URL, and
// windows of the system. And it reports what the UI's own script can't report yet, because it failed to load.
constexpr wchar_t kBootstrap[] = LR"js((() => {
  for (const name of ["RTCPeerConnection", "webkitRTCPeerConnection", "RTCDataChannel", "WebTransport", "showOpenFilePicker",
                      "showSaveFilePicker", "showDirectoryPicker", "EyeDropper", "documentPictureInPicture"]) delete window[name];
  for (const name of ["share", "canShare", "registerProtocolHandler"]) delete Navigator.prototype[name];
  const port = window === top && window.chrome && chrome.webview;
  if (!port) return;
  const send = port.postMessage.bind(port);
  const short = url => String(url).replace(location.origin + "/", "");
  let budget = 50;
  const report = message => { if (budget-- > 0) send(JSON.stringify(message)); };
  addEventListener("error", e => {
    const source = e.target !== window && e.target && (e.target.src || e.target.href);
    if (source) {
      const vital = e.target.localName === "script" || e.target.localName === "link";
      report({ t: vital ? "_error" : "_warn", m: "couldn't load " + short(source) });
    } else if (e.message) {
      report({ t: "_error", m: e.message + (e.filename ? ` (${short(e.filename)}:${e.lineno}:${e.colno})` : "") });
    }
  }, true);
  addEventListener("unhandledrejection", e => report({ t: "_error", m: "Unhandled rejection: " + (e.reason && e.reason.stack || e.reason) }));
  addEventListener("securitypolicyviolation", e => report({ t: "_warn", m: `blocked by the sandbox: ${e.effectiveDirective} ${short(e.blockedURI)}` }));
})())js";

COREWEBVIEW2_COLOR color(uint32_t rgb) {
  return {255, static_cast<BYTE>(rgb >> 16), static_cast<BYTE>(rgb >> 8), static_cast<BYTE>(rgb)};
}

const char* reason_text(COREWEBVIEW2_PROCESS_FAILED_REASON reason) {
  switch (reason) {
    case COREWEBVIEW2_PROCESS_FAILED_REASON_OUT_OF_MEMORY: return "ran out of memory";
    case COREWEBVIEW2_PROCESS_FAILED_REASON_LAUNCH_FAILED: return "couldn't be started";
    case COREWEBVIEW2_PROCESS_FAILED_REASON_TERMINATED: return "was ended from outside";
    case COREWEBVIEW2_PROCESS_FAILED_REASON_INTEGRITY_FAILURE: return "was blocked by Windows";
    default: return "crashed";
  }
}

int hex_digit(wchar_t c) {
  return c >= L'0' && c <= L'9' ? c - L'0' : c >= L'a' && c <= L'f' ? c - L'a' + 10 : c >= L'A' && c <= L'F' ? c - L'A' + 10 : -1;
}

// The path of a URL as UTF-8, without %xx escapes. Empty if it's malformed.
std::string decode_path(std::wstring_view path) {
  std::string out;
  for (size_t i = 0; i < path.size(); ++i) {
    if (path[i] != L'%') {
      if (path[i] >= 0x80) return {};
      out += static_cast<char>(path[i]);
      continue;
    }
    const int hi = i + 2 < path.size() ? hex_digit(path[i + 1]) : -1;
    const int lo = i + 2 < path.size() ? hex_digit(path[i + 2]) : -1;
    if (hi < 0 || lo < 0) return {};
    out += static_cast<char>(hi * 16 + lo);
    i += 2;
  }
  return out;
}

}  // namespace

// ---------------------------------------------------------------------------------------------------------------------

std::shared_ptr<WebEnvironment> WebEnvironment::start(std::shared_ptr<BrowserFolder> folder) {
  std::shared_ptr<WebEnvironment> self(new WebEnvironment(std::move(folder)));
  self->folder_->when_usable([weak = std::weak_ptr(self)] {
    if (const auto environment = weak.lock()) environment->launch();
  });
  return self;
}

void WebEnvironment::launch() {
  if (ended_) return;
  auto options = Microsoft::WRL::Make<CoreWebView2EnvironmentOptions>();
  options->put_AdditionalBrowserArguments(kBrowserArguments);
  options->put_IsCustomCrashReportingEnabled(TRUE);  // crash dumps stay here instead of going to Microsoft
  options->put_EnableTrackingPrevention(FALSE);      // no network, nothing to prevent: saves start-up work
  options->put_AreBrowserExtensionsEnabled(FALSE);

  const HRESULT hr = CreateCoreWebView2EnvironmentWithOptions(
      nullptr, folder_->path().c_str(), options.Get(),
      Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
          [self = shared_from_this()](HRESULT result, ICoreWebView2Environment* environment) -> HRESULT {
            if (SUCCEEDED(result)) result = environment->QueryInterface(IID_PPV_ARGS(&self->environment_));
            EventRegistrationToken token;
            if (SUCCEEDED(result))
              result = self->environment_->add_BrowserProcessExited(
                  Callback<ICoreWebView2BrowserProcessExitedEventHandler>(
                      [weak = std::weak_ptr(self)](ICoreWebView2Environment*, ICoreWebView2BrowserProcessExitedEventArgs*) -> HRESULT {
                        if (const auto ended = weak.lock()) ended->ended_ = true;
                        return S_OK;
                      })
                      .Get(),
                  &token);
            self->finish(result);
            return S_OK;
          })
          .Get());
  if (FAILED(hr)) finish(hr);
}

void WebEnvironment::works(ICoreWebView2& page) {
  if (std::exchange(has_worked_, true)) return;
  UINT32 id = 0;
  if (SUCCEEDED(page.get_BrowserProcessId(&id))) folder_->remember(id);
}

void WebEnvironment::kill() {
  ended_ = true;
  folder_->end_browser();
}

void WebEnvironment::finish(HRESULT hr) {
  result_ = hr;
  if (FAILED(hr)) ended_ = true;
  std::vector<Ready> waiting;
  waiting.swap(waiting_);
  for (auto& ready : waiting) ready(hr);
}

void WebEnvironment::when_ready(Ready ready) {
  if (result_) ready(*result_);
  else waiting_.push_back(std::move(ready));
}

std::vector<DWORD> WebEnvironment::process_ids() const {
  std::vector<DWORD> ids;
  ComPtr<ICoreWebView2ProcessInfoCollection> infos;
  UINT count = 0;
  if (!environment_ || FAILED(environment_->GetProcessInfos(&infos)) || FAILED(infos->get_Count(&count))) return ids;
  for (UINT i = 0; i < count; ++i) {
    ComPtr<ICoreWebView2ProcessInfo> info;
    INT32 id = 0;
    if (SUCCEEDED(infos->GetValueAtIndex(i, &info)) && SUCCEEDED(info->get_ProcessId(&id))) ids.push_back(static_cast<DWORD>(id));
  }
  return ids;
}

// ---------------------------------------------------------------------------------------------------------------------

WebPage::WebPage(std::shared_ptr<WebEnvironment> environment, std::shared_ptr<const Package> package, Options options,
                 WebPageClient& client)
    : self_(std::make_shared<WebPage*>(this)),
      environment_(std::move(environment)),
      package_(std::move(package)),
      options_(std::move(options)),
      client_(client) {
  // Chromium gives each site its own process. A site is the registrable domain, so every page gets a new one, also
  // across instances of the app, which may share the browser. The ending .invalid never exists on any network.
  static std::atomic<uint32_t> counter{0};
  wchar_t name[80];
  swprintf_s(name, L"https://dia%u-%lx.invalid", ++counter, GetCurrentProcessId());
  origin_ = name;

  environment_->when_ready([weak = std::weak_ptr(self_)](HRESULT hr) {
    const auto self = weak.lock();
    if (!self) return;
    if (hr == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND)) (*self)->lost(true, "the WebView2 runtime isn't installed on this PC");
    else if (FAILED(hr)) (*self)->lost(true, "WebView2 couldn't start: " + hresult_text(hr));
    else (*self)->create_controller();
  });
}

WebPage::~WebPage() {
  self_.reset();
  end();
}

void WebPage::end() {
  lost_ = true;
  view_.Reset();
  if (controller_) controller_->Close();
  controller_.Reset();
}

void WebPage::lost(bool browser, std::string why) {
  if (lost_) return;
  lost_ = true;
  client_.page_lost(browser, std::move(why));
}

void WebPage::create_controller() {
  ICoreWebView2Environment13* env = environment_->get();
  ComPtr<ICoreWebView2ControllerOptions> options;
  HRESULT hr = env->CreateCoreWebView2ControllerOptions(&options);
  if (SUCCEEDED(hr)) {
    // Nothing a page stores outlives it, so keep it off the disk.
    options->put_IsInPrivateModeEnabled(TRUE);
    ComPtr<ICoreWebView2ControllerOptions3> colored;
    if (SUCCEEDED(options.As(&colored))) colored->put_DefaultBackgroundColor(color(options_.background));

    hr = env->CreateCoreWebView2ControllerWithOptions(
        options_.parent, options.Get(),
        Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
            [weak = std::weak_ptr(self_)](HRESULT result, ICoreWebView2Controller* controller) -> HRESULT {
              const auto self = weak.lock();
              if (self) return (*self)->controller_ready(result, controller);
              if (controller) controller->Close();
              return S_OK;
            })
            .Get());
  }
  if (FAILED(hr)) lost(false, "the web view couldn't be created: " + hresult_text(hr));
}

HRESULT WebPage::controller_ready(HRESULT hr, ICoreWebView2Controller* controller) {
  if (lost_) {
    if (controller) controller->Close();
    return S_OK;
  }
  ComPtr<ICoreWebView2> view;
  if (SUCCEEDED(hr)) hr = controller->QueryInterface(IID_PPV_ARGS(&controller_));
  if (SUCCEEDED(hr)) hr = controller_->get_CoreWebView2(&view);
  if (SUCCEEDED(hr)) hr = view.As(&view_);
  if (SUCCEEDED(hr)) environment_->works(*view_.Get());
  if (FAILED(hr)) {
    lost(false, hr == E_NOINTERFACE ? std::string("the WebView2 runtime on this PC is too old")
                                    : "the web view couldn't be created: " + hresult_text(hr));
    return S_OK;
  }
  if (!configure()) {
    lost(false, "the web view couldn't be locked down");
    return S_OK;
  }

  // Nobody listens to the event that comes instead of the dialog, so <input type=file> does nothing.
  devtools("Page.enable", "{}", nullptr);
  devtools("Page.setInterceptFileChooserDialog", R"({"enabled":true})", [this](bool ok, const std::string& error) {
    if (!ok) lost(false, "the web view couldn't be locked down: " + error);
  });

  // The page may only load after its scripts are registered, or they would miss it.
  const auto then_load = [this, weak = std::weak_ptr(self_)] {
    return Callback<ICoreWebView2AddScriptToExecuteOnDocumentCreatedCompletedHandler>(
        [weak](HRESULT result, LPCWSTR) -> HRESULT {
          const auto self = weak.lock();
          if (!self) return S_OK;
          if (FAILED(result)) (*self)->lost(false, "the page couldn't be prepared: " + hresult_text(result));
          else (*self)->load();
          return S_OK;
        });
  };
  if (options_.init.empty()) {
    hr = view_->AddScriptToExecuteOnDocumentCreated(kBootstrap, then_load().Get());
  } else {
    hr = view_->AddScriptToExecuteOnDocumentCreated(kBootstrap, nullptr);
    if (SUCCEEDED(hr)) hr = view_->AddScriptToExecuteOnDocumentCreated(to_wide(options_.init).c_str(), then_load().Get());
  }
  if (FAILED(hr)) lost(false, "the page couldn't be prepared: " + hresult_text(hr));
  return S_OK;
}

void WebPage::load() {
  const HRESULT hr = view_->Navigate((origin_ + L"/web/index.html").c_str());
  if (FAILED(hr)) lost(false, "the page couldn't be loaded: " + hresult_text(hr));
  else client_.page_loading();
}

// Everything that isn't needed is switched off, and everything the page might ask for is refused.
bool WebPage::configure() {
  bool ok = true;
  const auto must = [&ok](HRESULT hr) { ok = ok && SUCCEEDED(hr); };

  must(controller_->put_Bounds(options_.bounds));
  must(controller_->put_AllowExternalDrop(FALSE));
  if (options_.scale > 0) {
    must(controller_->put_ShouldDetectMonitorScaleChanges(FALSE));
    must(controller_->put_RasterizationScale(options_.scale));
  }
  must(controller_->put_IsVisible(visible_));

  ComPtr<ICoreWebView2Settings> basic;
  ComPtr<ICoreWebView2Settings9> s;
  must(view_->get_Settings(&basic));
  if (!ok || FAILED(basic.As(&s))) return false;
  must(s->put_IsScriptEnabled(TRUE));
  must(s->put_IsWebMessageEnabled(TRUE));
  must(s->put_AreDefaultScriptDialogsEnabled(FALSE));
  must(s->put_IsStatusBarEnabled(FALSE));
  must(s->put_AreDevToolsEnabled(FALSE));
  must(s->put_AreDefaultContextMenusEnabled(FALSE));
  must(s->put_AreHostObjectsAllowed(FALSE));
  must(s->put_IsZoomControlEnabled(FALSE));
  must(s->put_IsBuiltInErrorPageEnabled(FALSE));
  must(s->put_AreBrowserAcceleratorKeysEnabled(FALSE));
  must(s->put_IsPasswordAutosaveEnabled(FALSE));
  must(s->put_IsGeneralAutofillEnabled(FALSE));
  must(s->put_IsPinchZoomEnabled(FALSE));
  must(s->put_IsSwipeNavigationEnabled(FALSE));
  must(s->put_IsReputationCheckingRequired(FALSE));
  must(s->put_IsNonClientRegionSupportEnabled(TRUE));  // app-region: drag

  // Handlers must not keep the page alive, and may be called after it's gone.
  EventRegistrationToken token;
  const std::weak_ptr<WebPage*> weak = self_;

  must(view_->AddWebResourceRequestedFilterWithRequestSourceKinds(L"*", COREWEBVIEW2_WEB_RESOURCE_CONTEXT_ALL,
                                                                  COREWEBVIEW2_WEB_RESOURCE_REQUEST_SOURCE_KINDS_ALL));
  must(view_->add_WebResourceRequested(
      Callback<ICoreWebView2WebResourceRequestedEventHandler>(
          [weak](ICoreWebView2*, ICoreWebView2WebResourceRequestedEventArgs* args) -> HRESULT {
            const auto self = weak.lock();
            return self ? (*self)->serve(args) : E_ABORT;
          })
          .Get(),
      &token));

  must(view_->add_NavigationStarting(
      Callback<ICoreWebView2NavigationStartingEventHandler>(
          [weak](ICoreWebView2*, ICoreWebView2NavigationStartingEventArgs* args) -> HRESULT {
            // Only the first navigation is ours. Later ones, reloads included, come from the page.
            const auto self = weak.lock();
            CoString uri;
            args->get_Uri(uri.out());
            const bool allow = self && !(*self)->navigated_ && uri.view() == (*self)->origin_ + L"/web/index.html";
            if (allow) (*self)->navigated_ = true;
            return allow ? S_OK : args->put_Cancel(TRUE);
          })
          .Get(),
      &token));

  must(view_->add_FrameNavigationStarting(
      Callback<ICoreWebView2NavigationStartingEventHandler>(
          [](ICoreWebView2*, ICoreWebView2NavigationStartingEventArgs* args) -> HRESULT { return args->put_Cancel(TRUE); })
          .Get(),
      &token));

  must(view_->add_NewWindowRequested(
      Callback<ICoreWebView2NewWindowRequestedEventHandler>(
          [](ICoreWebView2*, ICoreWebView2NewWindowRequestedEventArgs* args) -> HRESULT { return args->put_Handled(TRUE); })
          .Get(),
      &token));

  must(view_->add_PermissionRequested(
      Callback<ICoreWebView2PermissionRequestedEventHandler>(
          [](ICoreWebView2*, ICoreWebView2PermissionRequestedEventArgs* args) -> HRESULT {
            return args->put_State(COREWEBVIEW2_PERMISSION_STATE_DENY);
          })
          .Get(),
      &token));

  must(view_->add_DownloadStarting(
      Callback<ICoreWebView2DownloadStartingEventHandler>(
          [](ICoreWebView2*, ICoreWebView2DownloadStartingEventArgs* args) -> HRESULT {
            args->put_Handled(TRUE);
            return args->put_Cancel(TRUE);
          })
          .Get(),
      &token));

  must(view_->add_LaunchingExternalUriScheme(
      Callback<ICoreWebView2LaunchingExternalUriSchemeEventHandler>(
          [](ICoreWebView2*, ICoreWebView2LaunchingExternalUriSchemeEventArgs* args) -> HRESULT { return args->put_Cancel(TRUE); })
          .Get(),
      &token));

  ComPtr<ICoreWebView2_27> newer;
  if (SUCCEEDED(view_.As(&newer)))
    must(newer->add_ScreenCaptureStarting(
        Callback<ICoreWebView2ScreenCaptureStartingEventHandler>(
            [](ICoreWebView2*, ICoreWebView2ScreenCaptureStartingEventArgs* args) -> HRESULT { return args->put_Cancel(TRUE); })
            .Get(),
        &token));

  must(view_->add_ProcessFailed(
      Callback<ICoreWebView2ProcessFailedEventHandler>(
          [weak](ICoreWebView2*, ICoreWebView2ProcessFailedEventArgs* args) -> HRESULT {
            const auto self = weak.lock();
            COREWEBVIEW2_PROCESS_FAILED_KIND kind;
            if (!self || FAILED(args->get_ProcessFailedKind(&kind))) return S_OK;
            if (kind == COREWEBVIEW2_PROCESS_FAILED_KIND_BROWSER_PROCESS_EXITED) {
              (*self)->environment_->ended_ = true;
              (*self)->lost(true, "the browser process ended");
            } else if (kind == COREWEBVIEW2_PROCESS_FAILED_KIND_RENDER_PROCESS_EXITED) {
              COREWEBVIEW2_PROCESS_FAILED_REASON reason = COREWEBVIEW2_PROCESS_FAILED_REASON_UNEXPECTED;
              ComPtr<ICoreWebView2ProcessFailedEventArgs2> more;
              if (SUCCEEDED(args->QueryInterface(IID_PPV_ARGS(&more)))) more->get_Reason(&reason);
              (*self)->lost(false, std::string("its process ") + reason_text(reason));
            }
            // The browser restarts its other helpers by itself. A stuck page is the watchdog's business.
            return S_OK;
          })
          .Get(),
      &token));

  must(view_->add_WebMessageReceived(
      Callback<ICoreWebView2WebMessageReceivedEventHandler>(
          [weak](ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs* args) -> HRESULT {
            const auto self = weak.lock();
            CoString text;
            // Fails if the page posted something else than a string.
            const bool is_text = SUCCEEDED(args->TryGetWebMessageAsString(text.out()));
            if (self) (*self)->client_.page_message(is_text ? to_utf8(text.view()) : std::string());
            return S_OK;
          })
          .Get(),
      &token));

  must(controller_->add_AcceleratorKeyPressed(
      Callback<ICoreWebView2AcceleratorKeyPressedEventHandler>(
          [weak](ICoreWebView2Controller*, ICoreWebView2AcceleratorKeyPressedEventArgs* args) -> HRESULT {
            const auto self = weak.lock();
            COREWEBVIEW2_KEY_EVENT_KIND kind;
            UINT key = 0;
            COREWEBVIEW2_PHYSICAL_KEY_STATUS status{};
            if (!self || FAILED(args->get_KeyEventKind(&kind)) || FAILED(args->get_VirtualKey(&key)) ||
                FAILED(args->get_PhysicalKeyStatus(&status)))
              return S_OK;
            const bool down = kind == COREWEBVIEW2_KEY_EVENT_KIND_KEY_DOWN || kind == COREWEBVIEW2_KEY_EVENT_KIND_SYSTEM_KEY_DOWN;
            return (*self)->client_.page_key(key, down, status.WasKeyDown) ? args->put_Handled(TRUE) : S_OK;
          })
          .Get(),
      &token));

  const auto on_focus = [weak](bool has_focus) {
    return Callback<ICoreWebView2FocusChangedEventHandler>([weak, has_focus](ICoreWebView2Controller*, IUnknown*) -> HRESULT {
      if (const auto self = weak.lock()) (*self)->client_.page_focus(has_focus);
      return S_OK;
    });
  };
  must(controller_->add_GotFocus(on_focus(true).Get(), &token));
  must(controller_->add_LostFocus(on_focus(false).Get(), &token));
  return ok;
}

const PackageFile* WebPage::file_for(std::wstring_view uri) const {
  if (uri.size() <= origin_.size() || uri.substr(0, origin_.size()) != origin_ || uri[origin_.size()] != L'/') return nullptr;
  uri.remove_prefix(origin_.size() + 1);
  const std::string path = decode_path(uri.substr(0, uri.find_first_of(L"?#")));
  // The sources and the engine's files are in there too, but they are none of the page's business.
  const bool allowed = path.starts_with("web/") || path.starts_with("assets/");
  return allowed ? package_->find(path) : nullptr;
}

HRESULT WebPage::serve(ICoreWebView2WebResourceRequestedEventArgs* args) {
  if (lost_) return E_ABORT;
  ComPtr<ICoreWebView2WebResourceRequest> request;
  CoString uri;
  HRESULT hr = args->get_Request(&request);
  if (SUCCEEDED(hr)) hr = request->get_Uri(uri.out());
  if (FAILED(hr)) return hr;

  const PackageFile* const file = file_for(uri.view());
  const bool is_new = file && served_.insert(file).second;
  if (!is_new && requests_.add(0, static_cast<double>(GetTickCount64()))) {
    // It would keep this thread busy, and even more so the browser, which then has no time for any other UI.
    lost(false, "it requested files in an endless loop");
    return E_ABORT;
  }

  ComPtr<ICoreWebView2WebResourceResponse> response;
  if (file) {
    std::wstring headers = L"Content-Type: " + to_wide(file->type);
    if (file->type.starts_with("text/") && file->type.find("charset") == std::string::npos) headers += L"; charset=utf-8";
    headers += L"\r\n";
    headers += kSecurityHeaders;
    ComPtr<IStream> body;
    if (!file->bytes.empty())
      body.Attach(SHCreateMemStream(reinterpret_cast<const BYTE*>(file->bytes.data()), static_cast<UINT>(file->bytes.size())));
    hr = environment_->get()->CreateWebResourceResponse(body.Get(), 200, L"OK", headers.c_str(), &response);
  } else {
    // An answer from here means the request never reaches the network.
    const bool own = uri.view().starts_with(origin_ + L"/");
    hr = environment_->get()->CreateWebResourceResponse(nullptr, own ? 404 : 403, own ? L"Not in the package" : L"Blocked",
                                                        L"Cache-Control: no-store", &response);
  }
  return SUCCEEDED(hr) ? args->put_Response(response.Get()) : hr;
}

void WebPage::post(std::string_view text) {
  if (view_ && !lost_) view_->PostWebMessageAsString(to_wide(text).c_str());
}

bool WebPage::post_buffer(ICoreWebView2SharedBuffer* buffer, std::string_view description_json) {
  return view_ && !lost_ &&
         SUCCEEDED(view_->PostSharedBufferToScript(buffer, COREWEBVIEW2_SHARED_BUFFER_ACCESS_READ_ONLY,
                                                   to_wide(description_json).c_str()));
}

void WebPage::set_bounds(const RECT& bounds) {
  options_.bounds = bounds;
  if (controller_) controller_->put_Bounds(bounds);
}

void WebPage::window_moved() {
  if (controller_) controller_->NotifyParentWindowPositionChanged();
}

void WebPage::set_visible(bool visible) {
  if (visible_ == visible) return;
  visible_ = visible;
  if (!controller_) return;
  // With the low level, Windows may use the memory of the page's process for other things. It takes no longer to wake up.
  if (visible) view_->put_MemoryUsageTargetLevel(COREWEBVIEW2_MEMORY_USAGE_TARGET_LEVEL_NORMAL);
  controller_->put_IsVisible(visible);
  if (!visible) view_->put_MemoryUsageTargetLevel(COREWEBVIEW2_MEMORY_USAGE_TARGET_LEVEL_LOW);
}

void WebPage::focus() {
  if (controller_) controller_->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
}

double WebPage::scale() const {
  double scale = 1;
  if (controller_) controller_->get_RasterizationScale(&scale);
  return scale;
}

void WebPage::devtools(const char* method, std::string_view params_json, DevToolsDone done) {
  if (!view_ || lost_) return;
  view_->CallDevToolsProtocolMethod(
      to_wide(method).c_str(), to_wide(params_json).c_str(),
      Callback<ICoreWebView2CallDevToolsProtocolMethodCompletedHandler>(
          [weak = std::weak_ptr(self_), done = std::move(done)](HRESULT hr, LPCWSTR json) -> HRESULT {
            if (weak.lock() && done) done(SUCCEEDED(hr), json ? to_utf8(json) : hresult_text(hr));
            return S_OK;
          })
          .Get());
}

void WebPage::run_script(std::string_view expression, ScriptDone done) {
  const auto fail = [](const ScriptDone& to, const std::string& answer) {
    Json error;
    parse_json(answer, error);
    to(Json(), error.text("message", answer));
  };
  if (script_world_ == 0) {
    // The world belongs to the document, so it has to be made after loading. The first script that needs it does that.
    devtools("Page.getFrameTree", "{}", [this, fail, expression = std::string(expression), done = std::move(done)](bool ok, std::string answer) {
      Json tree;
      parse_json(answer, tree);
      const Json* frame = tree.find("frameTree") ? tree.find("frameTree")->find("frame") : nullptr;
      if (!ok || !frame) return fail(done, answer);
      const Json params = Json::object().set("frameId", frame->text("id")).set("worldName", "diastole");
      devtools("Page.createIsolatedWorld", to_json(params), [this, fail, expression, done](bool created, std::string world) {
        Json result;
        parse_json(world, result);
        if (!created || result.num("executionContextId") == 0) return fail(done, world);
        script_world_ = result.num("executionContextId");
        run_script(expression, done);
      });
    });
    return;
  }
  const Json params = Json::object()
                          .set("expression", expression)
                          .set("contextId", script_world_)
                          .set("awaitPromise", true)
                          .set("returnByValue", true);
  devtools("Runtime.evaluate", to_json(params), [fail, done = std::move(done)](bool ok, std::string answer) {
    Json reply;
    parse_json(answer, reply);
    const Json* result = reply.find("result");
    if (!ok || !result || reply.find("exceptionDetails")) return fail(done, answer);
    const Json* value = result->find("value");
    done(value ? *value : Json(), "");
  });
}

void WebPage::ask_browser(std::function<void()> done) {
  devtools("Browser.getVersion", "{}", [done = std::move(done)](bool, const std::string&) { done(); });
}

void WebPage::after_paint(std::function<void()> done) {
  // A frame's callback runs before that frame is painted, and on a busy PC the graphics process lags several frames
  // behind. Raised too early, a new page shows nothing but its background. So wait until the browser has noted that the
  // first frame with content went to the screen (a UI without any text or picture has only a first frame), and if that
  // took long, as long again.
  // If the PC doesn't paint at all, because its screen is off for example, a page that still runs is all one can ask for.
  // One that was on screen before can come back sooner: at worst it shows its old picture for a moment.
  run_script(R"js(new Promise(done => {
    const noted = name => performance.getEntriesByName(name).length > 0;
    let frames = 0, enough = Infinity;
    setTimeout(done, noted("first-contentful-paint") ? 800 : 2500);
    requestAnimationFrame(function next() {
      ++frames;
      if (enough === Infinity) {
        if (noted("first-contentful-paint")) enough = Math.max(3, 2 * frames - 3);
        else if (frames >= 8 && noted("first-paint")) enough = frames;
      }
      if (frames >= enough) done(); else requestAnimationFrame(next);
    });
  }))js",
             [done = std::move(done)](const Json&, const std::string& error) {
               if (error.empty()) done();
             });
}

void WebPage::capture(std::filesystem::path file, std::optional<Clip> clip, std::function<void(std::string error)> done) {
  Json params = Json::object().set("format", "png").set("optimizeForSpeed", true);
  if (clip)
    params.set("clip", Json::object().set("x", clip->x).set("y", clip->y).set("width", clip->width).set("height", clip->height).set("scale", 1));
  devtools("Page.captureScreenshot", to_json(params), [file = std::move(file), done = std::move(done)](bool ok, std::string answer) {
    Json result;
    parse_json(answer, result);
    if (!ok) return done(result.text("message", answer));
    const std::string png = base64_decode(result.text("data"));
    if (png.empty()) return done("the browser returned an empty picture");
    done(write_file(file, png) ? "" : "can't write " + path_to_utf8(file));
  });
}

void WebPage::find_process(std::function<void(DWORD pid)> done) {
  UINT32 wanted = 0;
  const HRESULT hr = !view_ || lost_ ? E_ABORT : view_->get_FrameId(&wanted);
  if (FAILED(hr)) return done(0);
  environment_->get()->GetProcessExtendedInfos(
      Callback<ICoreWebView2GetProcessExtendedInfosCompletedHandler>(
          [wanted, done = std::move(done)](HRESULT result, ICoreWebView2ProcessExtendedInfoCollection* infos) -> HRESULT {
            UINT count = 0;
            if (SUCCEEDED(result)) infos->get_Count(&count);
            for (UINT i = 0; i < count; ++i) {
              ComPtr<ICoreWebView2ProcessExtendedInfo> info;
              ComPtr<ICoreWebView2ProcessInfo> process;
              ComPtr<ICoreWebView2FrameInfoCollection> frames;
              ComPtr<ICoreWebView2FrameInfoCollectionIterator> it;
              INT32 pid = 0;
              if (FAILED(infos->GetValueAtIndex(i, &info)) || FAILED(info->get_ProcessInfo(&process)) ||
                  FAILED(process->get_ProcessId(&pid)) || FAILED(info->get_AssociatedFrameInfos(&frames)) ||
                  FAILED(frames->GetIterator(&it)))
                continue;
              for (BOOL has = FALSE; SUCCEEDED(it->get_HasCurrent(&has)) && has; it->MoveNext(&has)) {
                ComPtr<ICoreWebView2FrameInfo> frame;
                ComPtr<ICoreWebView2FrameInfo2> frame2;
                UINT32 id = 0;
                if (SUCCEEDED(it->GetCurrent(&frame)) && SUCCEEDED(frame.As(&frame2)) && SUCCEEDED(frame2->get_FrameId(&id)) &&
                    id == wanted) {
                  done(static_cast<DWORD>(pid));
                  return S_OK;
                }
              }
            }
            done(0);
            return S_OK;
          })
          .Get());
}

}  // namespace dia::win
