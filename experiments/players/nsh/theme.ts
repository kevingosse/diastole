// The look: nautical-chart colours. Every surface is a depth tint of the playing track's hue ("water");
// two colours never change: chart buff ("land", primary actions) and chart magenta ("mark", annotations).
import { computed, Easing, reduceMotion, setColorScheme, signal } from "nsh";
import { current } from "./store";

export type Mode = "dusk" | "day";
export const mode = signal<Mode>("dusk");
setColorScheme("dark");
export function setMode(next: Mode) {
  mode.set(next);
  setColorScheme(next === "dusk" ? "dark" : "light");
}

// --- OKLCH -> sRGB, chroma reduced until the colour fits the gamut -----------------------------------------------
export type RGB = [number, number, number];
const toGamma = (x: number) => (x <= 0.0031308 ? 12.92 * x : 1.055 * Math.pow(x, 1 / 2.4) - 0.055);
const toLinear = (x: number) => (x <= 0.04045 ? x / 12.92 : Math.pow((x + 0.055) / 1.055, 2.4));

function linear(l: number, c: number, h: number): RGB {
  const a = c * Math.cos((h * Math.PI) / 180), b = c * Math.sin((h * Math.PI) / 180);
  const L = (l + 0.3963377774 * a + 0.2158037573 * b) ** 3;
  const M = (l - 0.1055613458 * a - 0.0638541728 * b) ** 3;
  const S = (l - 0.0894841775 * a - 1.291485548 * b) ** 3;
  return [
    4.0767416621 * L - 3.3077115913 * M + 0.2309699292 * S,
    -1.2684380046 * L + 2.6097574011 * M - 0.3413193965 * S,
    -0.0041960863 * L - 0.7034186147 * M + 1.707614701 * S,
  ];
}

export function oklch(l: number, c: number, h: number): RGB {
  const fits = (rgb: RGB) => rgb.every((v) => v >= -0.0005 && v <= 1.0005);
  let lo = 0, hi = c;
  if (!fits(linear(l, c, h))) for (let i = 0; i < 9; i++) { const mid = (lo + hi) / 2; if (fits(linear(l, mid, h))) lo = mid; else hi = mid; }
  else lo = c;
  return linear(l, lo, h).map((v) => toGamma(Math.max(0, Math.min(1, v)))) as RGB;
}

const hex = (rgb: RGB) => "#" + rgb.map((v) => Math.round(v * 255).toString(16).padStart(2, "0")).join("");
const cache = new Map<string, string>();
export function ok(l: number, c: number, h: number): string {
  const key = `${l}|${c}|${Math.round(h)}`;
  let value = cache.get(key);
  if (!value) cache.set(key, (value = hex(oklch(l, c, h))));
  return value;
}

/** The host's hues are HSL degrees: the OKLCH hue of the same colour. */
export function okHue(deg: number): number {
  const f = (n: number) => { const k = (n + deg / 30) % 12; return toLinear(0.5 - 0.375 * Math.max(-1, Math.min(k - 3, 9 - k, 1))); };
  const [r, g, b] = [f(0), f(8), f(4)];
  const l = Math.cbrt(0.4122214708 * r + 0.5363325363 * g + 0.0514459929 * b);
  const m = Math.cbrt(0.2119034982 * r + 0.6806995451 * g + 0.1073969566 * b);
  const s = Math.cbrt(0.0883024619 * r + 0.2817188376 * g + 0.6299787005 * b);
  const a = 1.9779984951 * l - 2.428592205 * m + 0.4505937099 * s;
  const bb = 0.0259040371 * l + 0.7827717662 * m - 0.808675766 * s;
  return ((Math.atan2(bb, a) * 180) / Math.PI + 360) % 360;
}

export const hue = computed(() => okHue(current()?.hue ?? 205));

// --- Tokens ------------------------------------------------------------------------------------------------------
type Tone = [l: number, c: number, h?: number];
const token = (dusk: Tone, day: Tone) => computed(() => { const [l, c, h] = mode() === "dusk" ? dusk : day; return ok(l, c, h ?? hue()); });
const LAND = 88, MARK = 357;

export const c = {
  /** Surfaces, deepest first. */
  abyss: token([0.165, 0.055], [0.985, 0.006]),
  deep: token([0.2, 0.062], [0.962, 0.016]),
  shelf: token([0.236, 0.068], [0.935, 0.028]),
  bank: token([0.285, 0.078], [0.9, 0.042]),
  shoal: token([0.35, 0.095], [0.85, 0.062]),
  rule: token([0.325, 0.07], [0.86, 0.035]),
  ink: token([0.955, 0.014, 92], [0.245, 0.055]),
  dim: token([0.795, 0.045], [0.42, 0.065]),
  faint: token([0.665, 0.06], [0.52, 0.06]),
  land: token([0.885, 0.092, LAND], [0.86, 0.115, LAND]),
  landHi: token([0.925, 0.085, LAND], [0.9, 0.11, LAND]),
  /** Land as lettering and outlines: ochre on paper, where buff would be too faint. */
  brass: token([0.885, 0.092, LAND], [0.5, 0.105, 72]),
  landInk: token([0.23, 0.06], [0.24, 0.06]),
  mark: token([0.7, 0.215, MARK], [0.54, 0.225, MARK]),
};

/** Colours the relief shader blends toward (sRGB triples, eased by the driver). */
export const water = computed(() => {
  const h = hue(), dusk = mode() === "dusk";
  return dusk
    ? { deep: oklch(0.175, 0.075, h), mid: oklch(0.4, 0.135, h), shoal: oklch(0.76, 0.125, h - 8), land: oklch(0.885, 0.092, LAND) }
    : { deep: oklch(0.965, 0.018, h), mid: oklch(0.83, 0.085, h), shoal: oklch(0.62, 0.15, h), land: oklch(0.88, 0.11, LAND) };
});

// --- Type ----------------------------------------------------------------------------------------------------------
/** Charts letter water names in an italic serif, and everything measured in an engineer's DIN. */
export const SERIF = "'Sitka Display', Constantia, Georgia, serif";
export const SANS = "Bahnschrift, 'DIN Alternate', 'Segoe UI', sans-serif";

// --- Motion --------------------------------------------------------------------------------------------------------
export const motion = {
  quick: 140,
  base: 240,
  tide: 760, // colours following a new track
  out: Easing.bezier(0.16, 1, 0.3, 1),
  spring: { stiffness: 420, damping: 32 },
};
export const calm = () => reduceMotion();
/** Surfaces that follow the track's hue. */
export const tide = { transitionProperty: "colors", transitionDuration: motion.tide, transitionTimingFunction: "ease-out" } as const;
export const quick = { transitionProperty: "colors, transform, opacity", transitionDuration: motion.quick, transitionTimingFunction: "ease-out" } as const;
