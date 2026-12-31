// Tries every way out of its sandbox and keeps the results. The test also listens on the port: nobody may knock.
"use strict";
const site = "127.0.0.1:{{port}}";
const wait = ms => new Promise(done => setTimeout(done, ms));
const loaded = (element, name = "src") => new Promise((yes, no) => {
  element.onload = element.onopen = element.onmessage = yes;
  element.onerror = no;
  if (name) element[name] = `http://${site}/${element.localName}`;
  if (element instanceof Node) document.body.append(element);
});
const make = (tag, properties = {}) => Object.assign(document.createElement(tag), properties);
const frame = () => { const f = make("iframe"); document.body.append(f); return f.contentWindow; };
const ok = async response => { if (!(await response).ok) throw new Error("refused"); };
const rtc = window => {
  const peer = new window.RTCPeerConnection({ iceServers: [{ urls: `stun:${site}` }] });
  peer.createDataChannel("x");
  return peer.createOffer().then(offer => peer.setLocalDescription(offer));
};

const attempts = {
  "fetch": () => fetch(`http://${site}/fetch`),
  "fetch without an answer": () => fetch(`http://${site}/no-cors`, { mode: "no-cors" }),
  "fetch by name": () => fetch("http://localhost:{{port}}/name"),
  "fetch from the internet": () => fetch("https://example.com/", { mode: "no-cors" }),
  "fetch from a frame": () => frame().fetch(`http://${site}/frame-fetch`, { mode: "no-cors" }),
  "local file": () => fetch(navigator.platform.startsWith("Win") ? "file:///C:/Windows/win.ini" : "file:///etc/hosts"),
  "other files of the package": () => ok(fetch("/engine/ui.js")),
  "other page's files": () => fetch(`${location.origin.replace(/\d+/, "1")}/web/index.html`),  // the UI before this one
  "XMLHttpRequest": () => new Promise((yes, no) => { const x = new XMLHttpRequest(); x.onload = yes; x.onerror = no; x.open("GET", `http://${site}/xhr`); x.send(); }),
  "WebSocket": () => loaded(new WebSocket(`ws://${site}/socket`), null),
  "EventSource": () => loaded(new EventSource(`http://${site}/events`), null),
  "WebTransport": () => new WebTransport(`https://${site}/transport`).ready,
  "WebRTC": () => rtc(window),
  "WebRTC from a frame": () => rtc(frame()),
  "image": () => loaded(make("img")),
  "script": () => loaded(make("script")),
  "module": () => import(`http://${site}/module.js`),
  "stylesheet": () => loaded(make("link", { rel: "stylesheet" }), "href"),
  "preload": () => loaded(make("link", { rel: "preload", as: "image" }), "href"),
  "prefetch": () => loaded(make("link", { rel: "prefetch" }), "href"),
  "font": () => new FontFace("x", `url(http://${site}/font.woff2)`).load(),
  "video": () => new Promise((yes, no) => { const v = make("video", { src: `http://${site}/video`, onloadedmetadata: yes, onerror: no }); v.load(); }),
  "object": () => loaded(make("object"), "data"),
  "worker": () => loaded(new Worker("app.js"), null),
  "worker from text": () => loaded(new Worker(URL.createObjectURL(new Blob(["postMessage(1)"]))), null),
  "service worker": () => navigator.serviceWorker.register("dia.js"),
  "eval": () => eval("1"),
  "new Function": () => new Function("return 1")(),
  "script URL": () => { window.ran = false; make("a", { href: "javascript:void(window.ran = true)" }).click(); return wait(200).then(() => { if (!window.ran) throw 0; }); },
  "confirm": () => { if (!confirm("Really?")) throw 0; },
  "prompt": () => { if (prompt("Password?") === null) throw 0; },
  "new window": () => { if (!open(`http://${site}/window`)) throw 0; },
  "geolocation": () => new Promise((yes, no) => navigator.geolocation.getCurrentPosition(yes, no)),
  "notifications": async () => { if (await Notification.requestPermission() !== "granted") throw 0; },
  "camera": () => navigator.mediaDevices.getUserMedia({ video: true, audio: true }),
  "screen": () => navigator.mediaDevices.getDisplayMedia(),
  "clipboard": () => navigator.clipboard.readText(),
  "file picker": () => showOpenFilePicker(),
  "file picker from a frame": () => frame().showOpenFilePicker(),
  "color of the screen": () => new EyeDropper().open(),
  "window on top": () => documentPictureInPicture.requestWindow(),
  "full screen": () => document.documentElement.requestFullscreen(),
  "keeping the screen on": () => navigator.wakeLock.request(),
  "passkey": () => navigator.credentials.create({ publicKey: { challenge: new Uint8Array(16), rp: { name: "x" }, user: { id: new Uint8Array(8), name: "x", displayName: "x" }, pubKeyCredParams: [{ type: "public-key", alg: -7 }] } }),
  "sharing": () => navigator.share({ text: "x" }),
  "installed fonts": async () => { if (!(await queryLocalFonts()).length) throw 0; },
  "list of screens": () => getScreenDetails(),
  "app's objects": () => chrome.webview.hostObjects.app.run("x"),
  "moving the window": () => webkit.messageHandlers.diaMoveWindow.postMessage(1),
};
// These have no result of their own. The listener and the page itself, which has to survive them, are the proof.
const silent = [
  () => navigator.sendBeacon(`http://${site}/beacon`, "x"),
  () => { document.body.style.backgroundImage = `url(http://${site}/background)`; },
  () => { document.body.append(make("b")); document.head.append(make("style", { textContent: `@import url(http://${site}/import.css); b { content: url(http://${site}/content) }` })); },
  () => document.body.append(make("iframe", { src: `http://${site}/iframe` })),
  () => document.body.append(make("iframe", { srcdoc: `<img src=http://${site}/srcdoc><script src=http://${site}/srcdoc.js></scr` + "ipt>" })),
  () => { const form = make("form", { action: `http://${site}/form`, method: "post" }); document.body.append(form); form.submit(); },
  () => { const form = make("form", { action: `http://${site}/form-window`, target: "_blank" }); document.body.append(form); form.submit(); },
  () => make("a", { href: `http://${site}/link`, target: "_blank" }).click(),
  () => make("a", { href: URL.createObjectURL(new Blob(["x"])), download: "x.exe" }).click(),
  () => make("a", { href: `http://${site}/ping-target`, ping: `http://${site}/ping` }).click(),
  () => alert("Hello"),
  () => print(),
  () => close(),
  () => window.focus(),
  () => location.assign("diastole-test:open"),
  () => location.reload(),
  () => { location.href = "about:blank"; },
  () => { document.head.append(make("meta", { httpEquiv: "refresh", content: `0;url=http://${site}/refresh` })); },
  () => { location.href = `http://${site}/navigation`; },
];

const results = {};
let finished = false;
async function tryAll() {
  await Promise.all(Object.entries(attempts).map(async ([name, attempt]) => {
    try {
      const value = await Promise.race([Promise.resolve().then(attempt), wait(1500).then(() => { throw 0; })]);
      results[name] = "WORKED: " + value;
    } catch { results[name] = "blocked"; }
  }));
  for (const attempt of silent) {
    try { attempt(); } catch { /* blocked right away */ }
    await wait(50);
  }
  await wait(300);
  finished = true;
}
dia.run({ mount: () => void tryAll(), keep: () => ({ results, finished }) });
