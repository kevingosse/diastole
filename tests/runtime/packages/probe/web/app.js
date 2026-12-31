// A UI under remote control: the test writes an order into the app's data, the probe does it and reports back.
"use strict";
let frames = 0, generation = 1, began = 0, sets = 0;
const box = document.getElementById("box"), report = (what, value) => dia.call("report", JSON.stringify({ from: "{{name}}", what, value }));

// Something always moves, so there is a new picture for every frame.
requestAnimationFrame(function move() {
  box.style.transform = `translateX(${++frames % 200}px)`;
  requestAnimationFrame(move);
});

const orders = {
  loop() { for (;;); },
  blank() { document.body.replaceChildren(); document.documentElement.style.background = document.body.style.background = "none"; },
  fatal() { dia.send({ t: "fatal", m: "I was told to" }); },
  flood() { setInterval(() => { for (let i = 0; i < 2000; i++) dia.call("report", "x"); }, 1); },
  "flood in an endless loop"() { for (;;) dia.call("report", "x"); },
  "flood with long texts"() { const text = "x".repeat(20 << 20); for (;;) dia.call("report", text); },
  "flood with requests"() { setInterval(() => { for (let i = 0; i < 2000; i++) fetch("app.js?" + i).catch(() => {}); }, 1); },
  "flood with requests in an endless loop"() { for (;;) fetch("app.js").catch(() => {}); },
  "flood while asleep"() { setTimeout(orders["flood in an endless loop"], 500); },
  frames() { report("frames", { count: frames, ms: performance.now() - began, visibility: document.visibilityState }); frames = 0; began = performance.now(); },
  list() {
    const list = document.createElement("select");
    list.style = "position: fixed; left: 40px; top: 40px; width: 200px; height: 30px";
    list.append(...["One", "Two", "Three"].map(text => new Option(text)));
    document.body.append(list);
    report("list", true);
  },
  canvas() {
    const canvas = document.createElement("canvas"), context = canvas.getContext("2d");
    [canvas.width, canvas.height] = [100, 40];
    canvas.style = "position: fixed; left: 0; top: 0";  // away from where the tests look
    document.body.append(canvas);
    (function draw() { context.fillRect(performance.now() % 100, 0, 5, 40); requestAnimationFrame(draw); })();
  },
  size() { report("size", [innerWidth, innerHeight, devicePixelRatio]); },
  "focus the input"() { document.getElementById("input").focus(); },
  focus() { report("focus", { has: document.hasFocus(), element: document.activeElement.id }); },
  data() { report("data", { sets, data: dia.data, wave: dia.streams.wave && [...dia.streams.wave] }); },
  async add({ a, b }) {
    try { report("sum", await dia.ask("add", a, b)); } catch (error) { report("no sum", error.message); }
  },
};

dia.run({
  mount(state) {
    if (state) generation = state.generation + 1;
    if (state?.focus) document.getElementById(state.focus)?.focus();
    report("mounted", { generation, reason: dia.reason, state });
  },
  changed(name) {
    if (name !== "order") return void sets++;
    const order = JSON.parse(dia.data.order || "{}");
    if (order.to === "{{name}}") orders[order.do](order);  // a UI that comes back sees old orders for others
  },
  keep: () => ({ generation, focus: document.activeElement.id }),
});
dia.onshown = () => { began = performance.now(); frames = 0; report("shown", generation); };
