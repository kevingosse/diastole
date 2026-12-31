// Starts a UI inside a web view: says hello, mounts when the runtime answers, then keeps both sides informed.
import { flushSync, mount } from "svelte";
import Root from "./Root.svelte";
import { listen, log, post } from "./bridge.js";
import { load, receive, useStreams } from "./host.svelte.js";
import { report, restore, snapshot } from "dia:keep";
import { countMarks, restoreView, saveView } from "./view.js";

let started = false, failed = false;

// `bind:scrollTop` writes back what a scroll event has just told it. Setting the same position again would stop smooth scrolling.
for (const name of ["scrollTop", "scrollLeft"]) {
  const { get, set } = Object.getOwnPropertyDescriptor(Element.prototype, name);
  Object.defineProperty(Element.prototype, name, { configurable: true, get, set(value) { if (Math.abs(get.call(this) - value) >= 1) set.call(this, value); } });
}

for (const level of ["log", "info", "warn", "error", "debug"]) {
  const original = console[level];
  console[level] = (...parts) => { log(level === "error" || level === "warn" ? level : "info", ...parts); original.apply(console, parts); };
}
addEventListener("error", (event) => { if (event.error || event.message) log("error", event.error ?? event.message); });
addEventListener("unhandledrejection", (event) => log("error", event.reason));

listen((message) => {
  switch (message.t) {
    case "start": return start(message);
    case "ping": return post({ t: "pong", n: message.n });
    case "keep": return post({ t: "state", v: { ...snapshot(), view: saveView() } });
    case "shown": return document.documentElement.classList.add("dia-shown");
    default: receive(message);
  }
}, useStreams);
post({ t: "hello", v: 1 });

function start({ data, state, reason }) {
  if (started) return;
  started = true;
  const begin = performance.now();
  load(data);
  restore(state);
  try {
    // Only now: the UI's modules may read the app's data, and their state continues where the old UI's was.
    const { default: App } = require("dia:app");
    mount(Root, { target: document.body, props: { App, onfail: fail } });
    flushSync();
  } catch (error) {
    return fail(error);
  }
  if (failed) return;
  restoreView(state?.view);
  // A replacement continues where the old UI was: entrance animations are for a new window.
  if (reason === "swap" || reason === "rollback") for (const animation of document.getAnimations()) if (animation.effect?.getComputedTiming().endTime !== Infinity) animation.finish();
  if (report.reset.length) log("info", `state not kept, its type changed: ${report.reset.join(", ")}`);
  post({ t: "mounted", marks: countMarks(), ms: Math.round(performance.now() - begin), kept: report.kept });
  watchForBlank();
}

function fail(error) {
  if (failed) return;
  failed = true;
  log("error", error);
  post({ t: "fatal", m: String(error?.message ?? error) });
}

/** A UI that empties itself can't be used any more. Looks only when the page got much smaller. */
function watchForBlank() {
  document.body.querySelector("script")?.remove(); // in web views, the one that loaded this. It would count as content
  const elements = document.body.getElementsByTagName("*");
  let most = elements.length, timer;
  new MutationObserver(() => {
    most = Math.max(most, elements.length);
    if (timer || elements.length > most / 4) return;
    timer = setTimeout(() => {
      timer = undefined;
      if (!failed && countMarks(1) === 0) { failed = true; post({ t: "blank" }); }
    }, 400);
  }).observe(document.body, { childList: true, subtree: true });
}
