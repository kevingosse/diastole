// The UI's side of the messages in docs/architecture.md, as small as the tests allow. Real UIs get this from the kit.
//
//   dia.run({ mount(state) {...}, changed(name) {...}, keep() { return {...} } })
//
// dia.data and dia.streams hold what the app offers. dia.call() runs a command, dia.ask() one with an answer.
"use strict";

// In WebKit (macOS, Linux) this plays the part of WebView2's chrome.webview.
if (globalThis.webkit?.messageHandlers?.dia) (() => {
  const listeners = {}, port = webkit.messageHandlers.dia;
  globalThis.chrome = { webview: { postMessage: message => port.postMessage(message), addEventListener: (name, listener) => { listeners[name] = listener; } } };
  globalThis.__diaReceive = text => listeners.message({ data: text });
  let numbers;
  globalThis.__diaStreams = (base64, layout) => {
    const bytes = atob(base64);
    numbers ??= new Uint8Array(bytes.length);
    for (let i = 0; i < bytes.length; i++) numbers[i] = bytes.charCodeAt(i);
    if (layout) listeners.sharedbufferreceived({ getBuffer: () => numbers.buffer, additionalData: JSON.parse(layout) });
  };
})();

const dia = (() => {
  const send = message => chrome.webview.postMessage(JSON.stringify(message));
  const answers = new Map();
  const self = { data: {}, streams: {}, send, onshown: null };
  let ui, nextId = 1, visible = false;

  self.call = (name, ...args) => send({ t: "call", m: name, a: args });
  self.ask = (name, ...args) => new Promise((resolve, reject) => {
    answers.set(nextId, { resolve, reject });
    send({ t: "call", m: name, a: args, id: nextId++ });
  });
  self.log = (level, text) => send({ t: "log", l: level, m: String(text) });

  // Things one could see: elements inside the window with text of their own, a background, or a drawing.
  self.marks = () => {
    let count = 0;
    for (const e of document.body.querySelectorAll("*")) {
      const box = e.getBoundingClientRect(), style = getComputedStyle(e);
      if (box.width < 1 || box.height < 1 || box.right <= 0 || box.bottom <= 0 || box.left >= innerWidth || box.top >= innerHeight) continue;
      if (style.visibility === "hidden" || +style.opacity === 0) continue;
      const text = [...e.childNodes].some(n => n.nodeType === 3 && n.data.trim());
      if (text || e.localName === "canvas" || e.localName === "img" || style.backgroundImage !== "none" || style.backgroundColor !== "rgba(0, 0, 0, 0)") count++;
    }
    return count;
  };

  // "tracks[3].liked" -> ["tracks", 3, "liked"]
  const steps = path => [...path.matchAll(/([^.[\]]+)|\[(\d+)\]/g)].map(m => m[2] === undefined ? m[1] : +m[2]);
  const parent = keys => keys.slice(0, -1).reduce((value, key) => value[key], self.data);

  const apply = m => {
    const keys = steps(m.p), place = parent(keys);
    if (m.t === "set") place[keys.at(-1)] = m.v;
    else place[keys.at(-1)].splice(m.i, m.n, ...m.v);
    return keys[0];
  };
  const tell = names => { for (const name of new Set(names)) ui.changed?.(name); };

  const handlers = {
    start(m) {
      const began = performance.now();
      self.data = m.data;
      self.reason = m.reason;
      ui.mount(m.state);
      const marks = self.marks();
      visible = marks > 0;
      send({ t: "mounted", marks, ms: Math.round(performance.now() - began) });
    },
    set(m) { tell([apply(m)]); },
    splice(m) { tell([apply(m)]); },
    batch(m) { tell(m.m.map(apply)); },  // first everything, then the UI hears about it
    ret(m) { answers.get(m.id)?.resolve(m.v); answers.delete(m.id); },
    fail(m) { answers.get(m.id)?.reject(new Error(m.e)); answers.delete(m.id); },
    ping(m) {
      send({ t: "pong", n: m.n });
      if (visible && self.marks() === 0) { visible = false; send({ t: "blank" }); }
    },
    keep() { send({ t: "state", v: ui.keep?.() ?? {} }); },
    shown() { self.onshown?.(); },
  };

  self.run = implementation => {
    ui = implementation;
    chrome.webview.addEventListener("message", e => {
      const m = JSON.parse(e.data);
      try { handlers[m.t]?.(m); } catch (error) { send({ t: "fatal", m: error.stack }); }
    });
    chrome.webview.addEventListener("sharedbufferreceived", e => {
      const buffer = e.getBuffer();
      for (const [name, [offset, length]] of Object.entries(e.additionalData.streams)) self.streams[name] = new Float32Array(buffer, offset * 4, length);
    });
    send({ t: "hello", v: 1 });
  };
  return self;
})();
