// `import { paint, ... } from "ui"`, for the engine. Same behaviour as web/ui.svelte.js.
import { now } from "./clock.js";
import { formatNumber } from "./environment.js";
import { measure } from "./measure.js";

export { formatNumber };
const native = globalThis.__dia;
const moving = new Set();

export function paint(draw, running) {
  return (canvas) => {
    const painter = { canvas, draw, start: now() };
    if (canvas.id) native.observe(canvas.id);
    $effect(() => {
      if (running && !running()) return render(painter, now()); // read values are tracked: it's drawn again when one changes
      moving.add(painter);
      native.requestFrame();
      return () => moving.delete(painter);
    });
  };
}

/** Called for every frame, after everything else in the script has run. */
export function drawCanvases(time) {
  for (const painter of moving) render(painter, time);
  if (moving.size) native.requestFrame();
}

function render({ canvas, draw, start }, time) {
  if (!canvas.id) return;
  const { clientWidth: w, clientHeight: h } = canvas.size ?? measure(canvas);
  if (!w || !h) return;
  const g = native.beginCanvas(canvas.id);
  try { draw(g, (time - start) / 1000, w, h); } finally { native.endCanvas(); }
}

function media(query, pick) {
  const list = matchMedia(query);
  let current = $state(pick(list.matches));
  list.addEventListener("change", () => { current = pick(list.matches); });
  return { get current() { return current; } };
}
export const reducedMotion = media("(prefers-reduced-motion: reduce)", (on) => on);
export const colorScheme = media("(prefers-color-scheme: dark)", (dark) => (dark ? "dark" : "light"));
