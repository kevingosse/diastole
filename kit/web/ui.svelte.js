// `import { paint, ... } from "ui"`, for web views. The engine has its own version.
import { untrack } from "svelte";
import { Pen } from "./pen.js";
import { dice, LOOK_MS, STILL_MS } from "./still.js";

export function paint(draw, running) {
  return (canvas) => {
    const g = canvas.getContext("2d"), start = performance.now();
    let scale = 1;
    // Browsers measure shadows in device pixels, whatever the scale is. Here everything is in CSS pixels, as in the engine.
    for (const name of ["shadowBlur", "shadowOffsetX", "shadowOffsetY"]) {
      const { get, set } = Object.getOwnPropertyDescriptor(CanvasRenderingContext2D.prototype, name);
      Object.defineProperty(g, name, { get: () => get.call(g) / scale, set: (value) => set.call(g, value * scale) });
    }
    // `shown`: the number for the last drawing that a pen has followed. `rolled`: it depends on dice.
    let w = 0, h = 0, shown = null, rolled = false;
    const pen = new Pen(g), drawWith = (pen) => {
      const before = dice.thrown;
      draw(pen, (performance.now() - start) / 1000, w, h);
      if (dice.thrown !== before) rolled = true;
    };
    const render = (followed) => {
      w = canvas.clientWidth;
      h = canvas.clientHeight;
      scale = devicePixelRatio;
      const width = Math.round(w * scale), height = Math.round(h * scale);
      if (canvas.width !== width || canvas.height !== height) { canvas.width = width; canvas.height = height; shown = null; }
      if (!width || !height) return false;
      g.reset();
      g.scale(scale, scale);
      if (!followed) { drawWith(g); return false; }
      const before = shown;
      shown = pen.follow(drawWith, true);
      return shown !== before;
    };
    let resting = $state(false);
    // `diastole shot` shows every moment exactly.
    const mayRest = !running && !("__preview" in window);
    $effect(() => {
      let frame = 0, timer = 0;
      if (running && !running()) {
        render(); // read values are tracked: it's drawn again when one changes
      } else if (resting) {
        const look = () => {
          rolled = false;
          const same = canvas.clientWidth === w && canvas.clientHeight === h && devicePixelRatio === scale && pen.follow(drawWith, false) === shown;
          if (!same) render();
          if (!same || rolled) resting = false;
          return resting;
        };
        look(); // tracked, like above
        // As part of a frame, so that nothing happens while nobody can see it.
        const later = () => { timer = setTimeout(() => { frame = requestAnimationFrame(() => { if (untrack(look)) later(); }); }, LOOK_MS); };
        later();
      } else {
        // Following a drawing costs time, so it's done every few frames, not always after the same number of them: something
        // that blinks quickly could look the same every time.
        let changed = performance.now(), count = 0, next = 1, looks = 0;
        const step = () => {
          const followed = mayRest && ++count === next;
          rolled = false;
          if (untrack(() => render(followed)) || rolled) changed = performance.now();
          else if (followed && performance.now() - changed >= STILL_MS) { resting = true; return; }
          if (followed) next += 3 + (looks++ * 3) % 5;
          frame = requestAnimationFrame(step);
        };
        frame = requestAnimationFrame(step);
        return () => cancelAnimationFrame(frame);
      }
      const sizes = new ResizeObserver(() => { if (canvas.clientWidth !== w || canvas.clientHeight !== h) { untrack(render); resting = false; } });
      sizes.observe(canvas);
      return () => { sizes.disconnect(); clearTimeout(timer); cancelAnimationFrame(frame); };
    });
  };
}

const formats = new Map();
export function formatNumber(value, { decimals, compact, percent } = {}) {
  const key = `${decimals}${compact}${percent}`;
  if (!formats.has(key)) formats.set(key, new Intl.NumberFormat(undefined, {
    minimumFractionDigits: decimals, maximumFractionDigits: decimals ?? (compact ? 1 : 3),
    notation: compact ? "compact" : "standard", style: percent ? "percent" : "decimal",
  }));
  return formats.get(key).format(value);
}

function media(query, pick) {
  const list = matchMedia(query);
  let current = $state(pick(list.matches));
  list.addEventListener("change", () => { current = pick(list.matches); });
  return { get current() { return current; } };
}
export const isMac = navigator.platform.startsWith("Mac");
export const reducedMotion = media("(prefers-reduced-motion: reduce)", (on) => on);
export const colorScheme = media("(prefers-color-scheme: dark)", (dark) => (dark ? "dark" : "light"));
