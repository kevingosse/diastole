// Hand-written UIs in Diastole's own engine: what dia.js expects from a web view, made of what the engine offers.
"use strict";
{
  const native = globalThis.__dia, handlers = {};
  native.listen(text => handlers.message?.({ data: text }),
    (numbers, streams) => handlers.sharedbufferreceived?.({ getBuffer: () => numbers.buffer, additionalData: { streams } }));
  globalThis.chrome = { webview: { postMessage: message => native.post(message), addEventListener: (name, handler) => { handlers[name] = handler; } } };
  globalThis.document = {};
  globalThis.performance = { now: native.now };
}
