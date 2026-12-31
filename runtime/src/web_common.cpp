#include "web_common.h"

#include <cmath>

namespace dia {

namespace {

// 'sandbox' switches off dialogs, printing, popups and downloads. Forms may fire their submit event, but not send.
constexpr WebHeader kHeaders[] = {
    {"Content-Security-Policy",
     "default-src 'none'; script-src 'self'; style-src 'self' 'unsafe-inline'; img-src 'self' data: blob:; font-src 'self' data:; "
     "media-src 'self' data: blob:; connect-src 'self'; worker-src 'none'; frame-src 'none'; object-src 'none'; base-uri 'none'; "
     "form-action 'none'; sandbox allow-scripts allow-same-origin allow-forms"},
    // Everything a browser can switch off, except what stays inside the view, like sound.
    {"Permissions-Policy",
     "accelerometer=(), bluetooth=(), camera=(), captured-surface-control=(), clipboard-read=(), compute-pressure=(), deferred-fetch=(), "
     "deferred-fetch-minimal=(), digital-credentials-create=(), digital-credentials-get=(), display-capture=(), encrypted-media=(), "
     "fullscreen=(), geolocation=(), gyroscope=(), hid=(), identity-credentials-get=(), idle-detection=(), language-detector=(), "
     "local-fonts=(), local-network=(), local-network-access=(), loopback-network=(), magnetometer=(), microphone=(), midi=(), "
     "on-device-speech-recognition=(), otp-credentials=(), payment=(), picture-in-picture=(), private-state-token-issuance=(), "
     "private-state-token-redemption=(), publickey-credentials-create=(), publickey-credentials-get=(), screen-wake-lock=(), serial=(), "
     "speaker-selection=(), storage-access=(), summarizer=(), translator=(), usb=(), web-app-installation=(), window-management=(), "
     "xr-spatial-tracking=()"},
    {"X-Content-Type-Options", "nosniff"},
    {"X-DNS-Prefetch-Control", "off"},
    {"Referrer-Policy", "no-referrer"},
    {"Cache-Control", "no-store"},
};

int hex_digit(char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; }

// UTF-8, without %xx escapes. Empty if it's malformed.
std::string decode_path(std::string_view path) {
  std::string out;
  for (size_t i = 0; i < path.size(); ++i) {
    if (path[i] != '%') {
      if (static_cast<unsigned char>(path[i]) >= 0x80) return {};
      out += path[i];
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

const std::span<const WebHeader> kWebHeaders = kHeaders;

// It removes what no header covers: network access without a URL, and windows of the system. And it reports what the UI's
// own script can't report yet, because it failed to load.
const std::string_view kWebBootstrap = R"js((() => {
  for (const name of ["RTCPeerConnection", "webkitRTCPeerConnection", "RTCDataChannel", "WebTransport", "showOpenFilePicker",
                      "showSaveFilePicker", "showDirectoryPicker", "EyeDropper", "documentPictureInPicture"]) delete window[name];
  for (const name of ["share", "canShare", "registerProtocolHandler"]) delete Navigator.prototype[name];
  const port = window === top && (window.chrome?.webview ?? window.webkit?.messageHandlers?.dia);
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

// A frame's callback runs before that frame is painted, and on a busy PC the graphics process lags several frames behind.
// Raised too early, a new page shows nothing but its background. So wait until the browser has noted that the first frame
// with content went to the screen (a UI without any text or picture has only a first frame), and if that took long, as long
// again.
// If the PC doesn't paint at all, because its screen is off for example, a page that still runs is all one can ask for. One
// that was on screen before can come back sooner: at worst it shows its old picture for a moment.
const std::string_view kWebAfterPaint = R"js(new Promise(done => {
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
}))js";

const std::string_view kWebDragRegions = R"js(addEventListener("mousedown", event => {
  if (event.button !== 0 || getComputedStyle(event.target).getPropertyValue("--app-region").trim() !== "drag") return;
  event.preventDefault();
  event.stopImmediatePropagation();
  __diaMoveWindow(event.detail);
}, true))js";

std::string web_measure(double ms) {
  return R"js(new Promise(done => {
  const gaps = [], ms = )js" + std::to_string(std::lround(ms)) + R"js(, end = performance.now() + ms;
  setTimeout(() => done(gaps), ms + 500);  // in case there are no frames
  let last = 0;
  requestAnimationFrame(function next(now) {
    if (last) gaps.push(now - last);
    last = now;
    if (performance.now() < end) requestAnimationFrame(next); else done(gaps);
  });
}))js";
}

std::vector<double> read_frames(const Json& result) {
  std::vector<double> frames;
  if (result.is_array())
    for (const Json& v : result.items())
      if (v.is_number()) frames.push_back(v.number());
  return frames;
}

std::string content_type(const PackageFile& file) {
  const bool plain = file.type.starts_with("text/") && file.type.find("charset") == std::string::npos;
  return plain ? file.type + "; charset=utf-8" : file.type;
}

const PackageFile* web_file(const Package& package, std::string_view path) {
  if (path.empty() || path[0] != '/') return nullptr;
  const std::string name = decode_path(path.substr(1, path.find_first_of("?#") - 1));
  return name.starts_with("web/") || name.starts_with("assets/") ? package.find(name) : nullptr;
}

}  // namespace dia
