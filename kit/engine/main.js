// Starts a UI inside the engine. The counterpart of web/main.js.
import { mediaChanged } from "./environment.js";
import { flushSync, mount } from "svelte";
import { report, restore, snapshot } from "dia:keep";
import { listen, log, post } from "../web/bridge.js";
import { load, receive, useStreams } from "../web/host.svelte.js";
import Root from "../web/Root.svelte";
import { runFrame, runTimers } from "./clock.js";
import * as events from "./events.js";
import { population, renderer, root } from "./tree.js";
import { drawCanvases } from "./ui.svelte.js";
import { restoreView, saveView } from "./view.js";
import { wrote } from "./measure.js";

const native = globalThis.__dia;
let started = false, failed = false;

native.connect({
  ...events, mediaChanged,
  timers(time) { wrote(); runTimers(time); },
  frame(time) { wrote(); runFrame(time); },
  // After the frame's promises and effects have run, so that canvases draw what the rest of the picture shows.
  draw: drawCanvases,
  rejected: (reason) => log("error", reason),
});

listen((message) => {
  switch (message.t) {
    case "start": return start(message);
    case "ping": return post({ t: "pong", n: message.n });
    case "keep": return post({ t: "state", v: { ...snapshot(), view: saveView() } });
    case "shown": return;
    default: receive(message);
  }
}, useStreams);
post({ t: "hello", v: 1 });

function start({ data, state, reason }) {
  if (started) return;
  started = true;
  const begin = native.now();
  load(data);
  restore(state);
  try {
    // Only now: the UI's modules may read the app's data, and their state continues where the old UI's was.
    const { default: App } = require("dia:app");
    mount(Root, { target: root, renderer, props: { App, onfail: fail } });
    flushSync();
  } catch (error) {
    return fail(error);
  }
  if (failed) return;
  restoreView(state?.view);
  if (reason === "swap" || reason === "rollback") native.finishAnimations();
  if (report.reset.length) log("info", `state not kept, its type changed: ${report.reset.join(", ")}`);
  post({ t: "mounted", marks: native.marks(), ms: Math.round(native.now() - begin), kept: report.kept });
  watchForBlank();
}

/** A UI that empties itself can't be used any more. Looks only when it got much smaller, like web/main.js. */
function watchForBlank() {
  let timer;
  population.onfall = () => {
    timer ??= setTimeout(() => {
      timer = undefined;
      if (!failed && native.marks() === 0) { failed = true; post({ t: "blank" }); }
    }, 400);
  };
}

function fail(error) {
  if (failed) return;
  failed = true;
  log("error", error);
  post({ t: "fatal", m: String(error?.message ?? error) });
}
