// `import { paint, ... } from "ui"`, for web views. The engine has its own version.
import { untrack } from "svelte";

export function paint(draw, running) {
  return (canvas) => {
    const g = canvas.getContext("2d"), start = performance.now();
    let scale = 1;
    // Browsers measure shadows in device pixels, whatever the scale is. Here everything is in CSS pixels, as in the engine.
    for (const name of ["shadowBlur", "shadowOffsetX", "shadowOffsetY"]) {
      const { get, set } = Object.getOwnPropertyDescriptor(CanvasRenderingContext2D.prototype, name);
      Object.defineProperty(g, name, { get: () => get.call(g) / scale, set: (value) => set.call(g, value * scale) });
    }
    let w = 0, h = 0;
    const render = () => {
      w = canvas.clientWidth;
      h = canvas.clientHeight;
      scale = devicePixelRatio;
      const width = Math.round(w * scale), height = Math.round(h * scale);
      if (canvas.width !== width || canvas.height !== height) { canvas.width = width; canvas.height = height; }
      if (!width || !height) return;
      g.reset();
      g.scale(scale, scale);
      draw(g, (performance.now() - start) / 1000, w, h);
    };
    $effect(() => {
      if (running && !running()) {
        render(); // read values are tracked: it's drawn again when one changes
        const sizes = new ResizeObserver(() => { if (canvas.clientWidth !== w || canvas.clientHeight !== h) untrack(render); });
        sizes.observe(canvas);
        return () => sizes.disconnect();
      }
      let frame = requestAnimationFrame(function next() {
        untrack(render);
        frame = requestAnimationFrame(next);
      });
      return () => cancelAnimationFrame(frame);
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
