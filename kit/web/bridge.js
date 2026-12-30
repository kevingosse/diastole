// Carries messages between the UI and the runtime. The messages are described in docs/architecture.md.
// `__dia` exists in Diastole's own engine, `chrome.webview` in WebView2, `webkit` in WKWebView.

const engine = globalThis.__dia;
const webview = globalThis.chrome?.webview;
const webkit = globalThis.webkit?.messageHandlers?.dia;
const preview = globalThis.__preview; // only in `diastole shot`: a pretend app that answers commands

export function post(message) {
  if (preview) message = preview.sent(message);
  const text = JSON.stringify(message);
  if (engine) engine.post(text);
  else if (webview) webview.postMessage(text);
  else if (webkit) webkit.postMessage(text);
}

/** `onMessage` gets parsed messages, `onStreams` the shared numbers: a Float32Array and { name: [offset, length] }. */
export function listen(onMessage, onStreams) {
  if (preview) [onMessage, onStreams] = preview.connect(onMessage, onStreams);
  if (engine) engine.listen((text) => onMessage(JSON.parse(text)), onStreams);
  else if (webview) {
    webview.addEventListener("message", (event) => onMessage(typeof event.data === "string" ? JSON.parse(event.data) : event.data));
    webview.addEventListener("sharedbufferreceived", (event) => onStreams(new Float32Array(event.getBuffer()), event.additionalData.streams));
  } else {
    globalThis.__diaReceive = (text) => onMessage(JSON.parse(text));
    // WebKit has no memory that the app and the page both see. The numbers come as text whenever they changed, at most
    // once per frame, and always go into the same array.
    let numbers;
    globalThis.__diaStreams = (base64, layout) => {
      const bytes = globalThis.atob(base64);
      numbers ??= new Uint8Array(bytes.length);
      for (let i = 0; i < bytes.length; i++) numbers[i] = bytes.charCodeAt(i);
      if (layout) onStreams(new Float32Array(numbers.buffer), JSON.parse(layout).streams);
    };
  }
}

let last = "", repeats = 0;
/** Sends a line to the app's log. A line that repeats on every frame is sent only a few times. */
export function log(level, ...parts) {
  const text = parts.map(describe).join(" ").slice(0, 4000);
  if (text === last && ++repeats > 3) return;
  if (text !== last) { last = text; repeats = 0; }
  post({ t: "log", l: level, m: text });
}

function describe(value) {
  if (typeof value === "string") return value;
  if (value instanceof Error) return value.stack?.includes(value.message) ? value.stack : `${value.name}: ${value.message}\n${value.stack ?? ""}`;
  try { return JSON.stringify(value) ?? String(value); } catch { return String(value); }
}
