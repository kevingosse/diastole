// Says a lot of nonsense, before and after it's on screen. Nothing of it may reach the app or hurt anybody.
"use strict";
const raw = message => chrome.webview.postMessage(message);
function talk() {
  for (const text of ["", "x", "null", "[]", "{", "{}", '{"t":5}', '{"t":"nope"}', '{"t":"start"}', '{"t":"pong","n":-1}', '{"t":"state"}',
    '{"t":"log"}', '{"t":"log","l":"fatal","m":{"a":1}}', '{"t":"_error","m":"fake"}', '{"__proto__":{"t":"call"}}', "\u0000", "\ud800"]) raw(text);
  for (const value of [null, 5, true, {}, [], { t: "call", m: "pause", a: [] }]) raw(value);  // not even strings
  raw("[".repeat(1e6));
  raw(JSON.stringify({ t: "log", l: "info", m: "long ".repeat(2e6) }));
  raw(JSON.stringify({ t: "call", m: "x".repeat(1e6), a: [] }));
  raw("x".repeat(20e6));
  for (const [name, args] of [["formatDisk", []], ["", []], [null, []], ["constructor", []], ["play", [5]], ["play", ["t1", "t2"]], ["play", {}], ["play", "t1"],
    ["seek", []], ["seek", ["1"]], ["seek", [null]], ["seek", [{}]], ["setShuffle", [1]], ["moveInQueue", [1]], ["toggleLike", [["t1"]]]])
    raw(JSON.stringify({ t: "call", m: name, a: args, id: 1 }));
  raw('{"t":"call","m":"seek","a":[1e999]}');
  raw('{"t":"call","m":"seek"}');
  raw('{"t":"call","m":"pause","a":[],"id":{"x":1}}');
}
if (globalThis.__dia) dia.marks = () => 1;  // in the engine it has no elements, so it lies about that, too
dia.run({ mount: talk, keep: () => ({ polite: false }) });
dia.onshown = talk;
