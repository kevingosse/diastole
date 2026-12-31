// `import { paint, ... } from "ui"`, for the engine. Same behaviour as web/ui.svelte.js.
import { untrack } from "svelte";
import { dice, LOOK_MS, STILL_MS } from "../web/still.js";
import { now } from "./clock.js";
import { formatNumber } from "./environment.js";
import { measure } from "./measure.js";

export { formatNumber };
const native = globalThis.__dia;
const moving = new Set(), looking = new Set();

export function paint(draw, running) {
  return (canvas) => {
    let resting = $state(false);
    const painter = { canvas, draw, start: now(), changed: now(), rest: running ? null : (on) => (resting = on) };
    if (canvas.id) native.observe(canvas.id);
    $effect(() => {
      if (running ? !running() : resting) {
        const drawAgain = () => { if (render(painter, now()) && !running) resting = false; };
        drawAgain(); // read values are tracked: it's drawn again when one changes
        canvas.resized = () => { if (canvas.size.clientWidth !== painter.w || canvas.size.clientHeight !== painter.h) untrack(drawAgain); };
        if (!running) lookLater(painter);
        return () => { canvas.resized = null; clearTimeout(painter.timer); looking.delete(painter); };
      }
      painter.changed = now();
      moving.add(painter);
      native.requestFrame();
      return () => moving.delete(painter);
    });
    return () => { if (painter.id) native.forgetCanvas(painter.id); };
  };
}

/** As part of a frame, so that nothing happens while nobody can see it. */
function lookLater(painter) {
  painter.timer = setTimeout(() => { looking.add(painter); native.requestFrame(); }, LOOK_MS);
}

/** Called for every frame, after everything else in the script has run. */
export function drawCanvases(time) {
  for (const painter of moving) {
    if (render(painter, time)) painter.changed = time;
    else if (painter.rest && time - painter.changed >= STILL_MS) painter.rest(true);
  }
  for (const painter of looking) {
    looking.delete(painter);
    if (render(painter, time)) painter.rest(false); else lookLater(painter);
  }
  if (moving.size) native.requestFrame();
}

/** Returns whether it looks different now, or may do so next time. */
function render(painter, time) {
  const { canvas, draw, start } = painter;
  if (!canvas.id) return false;
  const { clientWidth: w, clientHeight: h } = canvas.size ?? measure(canvas);
  painter.w = w;
  painter.h = h;
  if (!w || !h) return false;
  const g = native.beginCanvas(canvas.id), first = painter.id !== canvas.id, before = dice.thrown;
  painter.id = canvas.id;
  let changed;
  try { draw(g, (time - start) / 1000, w, h); } finally { changed = native.endCanvas(first); }
  return changed || dice.thrown !== before;
}

function media(query, pick) {
  const list = matchMedia(query);
  let current = $state(pick(list.matches));
  list.addEventListener("change", () => { current = pick(list.matches); });
  return { get current() { return current; } };
}
export const isMac = false;  // the engine only exists for Windows so far
export const reducedMotion = media("(prefers-reduced-motion: reduce)", (on) => on);
export const colorScheme = media("(prefers-color-scheme: dark)", (dark) => (dark ? "dark" : "light"));
