// The artwork: cut-paper depth charts drawn on the GPU. `Relief` is the live one (the visualiser), `Cover` a still one.
import { computed, Shader, signal, type JSX } from "nsh";
import { app } from "./host";
import { calm, oklch, okHue, water, type RGB } from "./theme";
import { current, seedOf } from "./store";

const NOISE = /* wgsl */ `
fn hash(p: vec2f) -> f32 {
  let q = bitcast<vec2u>(vec2i(p)) * vec2u(1597334677u, 3812015801u);
  let n = (q.x ^ q.y) * 1597334677u;
  return f32((n ^ (n >> 15u)) >> 8u) / 16777215.0;
}
fn noise(p: vec2f) -> f32 {
  let i = floor(p);
  let f = p - i;
  let u = f * f * f * (f * (f * 6.0 - 15.0) + 10.0);
  return mix(mix(hash(i), hash(i + vec2f(1.0, 0.0)), u.x), mix(hash(i + vec2f(0.0, 1.0)), hash(i + vec2f(1.0, 1.0)), u.x), u.y);
}
fn fbm(p: vec2f) -> f32 {
  return noise(p) * 0.6 + noise(p * 2.03 + vec2f(17.1, 9.2)) * 0.28 + noise(p * 4.1 + vec2f(5.3, 31.7)) * 0.12;
}
`;

// One height field cut into sheets. A sheet's shadow is found from the slope: how far, toward the light, the next
// sheet's edge is. One evaluation a pixel, so it stays cheap at full resolution.
const RELIEF = /* wgsl */ `
struct Uniforms {
  hist: array<vec4f, 72>,
  deep: vec4f, mid: vec4f, shoal: vec4f, land: vec4f,
  center: vec2f, light: vec2f,
  phase: f32, radius: f32, drop: f32, seed: f32, night: f32, scrim: f32,
}
${NOISE}
const LEVELS: f32 = 13.0;

fn band(snap: i32, b: f32) -> f32 {
  let i = i32(floor(b));
  let f = b - floor(b);
  let i0 = clamp(i, 0, 23);
  let i1 = clamp(i + 1, 0, 23);
  let a0 = uniforms.hist[snap * 6 + i0 / 4][i0 % 4];
  let a1 = uniforms.hist[snap * 6 + i1 / 4][i1 % 4];
  return mix(a0, a1, f * f * (3.0 - 2.0 * f));
}
// The spectrum as it was "x" snapshots ago: sound travels outwards.
fn echo(x: f32, b: f32) -> f32 {
  let k = clamp(x - uniforms.phase + 1.0, 0.0, 10.99);
  let i = i32(floor(k));
  return mix(band(i, b), band(i + 1, b), k - floor(k));
}
fn height(p: vec2f) -> f32 {
  let t = nsh.time;
  let s = uniforms.seed * 57.0;
  let warp = vec2f(fbm(p * 0.0062 + vec2f(s, t * 0.035)), fbm(p * 0.0062 + vec2f(41.0 - t * 0.03, s))) - 0.5;
  let q = p - uniforms.center + warp * 150.0;
  let r = length(q);
  let u = abs(atan2(q.x, q.y)) / 3.14159265;
  let x = max(r - uniforms.radius * 0.45, 0.0) / (uniforms.radius * 0.46);
  let e = echo(x, u * 23.0);
  let calmed = exp(-x * 0.13) * smoothstep(0.0, uniforms.radius * 0.5, r);
  var h = 1.05 / (1.0 + pow(r / (uniforms.radius * 3.5), 1.65));
  h += (e - 0.12) * 0.3 * calmed;
  h += (fbm(p * 0.0105 + vec2f(s, 7.0 - t * 0.02)) - 0.5) * 0.3 * smoothstep(0.3, 2.6, x);
  let ring = (r - uniforms.drop * nsh.size.x * 0.9) / 46.0;
  h += exp(-ring * ring) * 0.2 * (1.0 - uniforms.drop) * step(0.001, uniforms.drop);
  return h;
}
fn sheet(l: f32) -> vec3f {
  let k = clamp(l / (LEVELS - 1.0), 0.0, 1.0);
  var c = mix(uniforms.deep.rgb, uniforms.mid.rgb, smoothstep(0.0, 0.62, k));
  c = mix(c, uniforms.shoal.rgb, smoothstep(0.52, 0.95, k));
  return mix(c, uniforms.land.rgb, step(LEVELS - 1.5, l));
}
fn shade(uv: vec2f) -> vec4f {
  let p = uv * nsh.size;
  let hh = clamp(height(p), 0.0, 0.999) * LEVELS;
  let slope = vec2f(dpdx(hh), dpdy(hh)) * nsh.scale;
  let steep = max(length(slope), 0.0005);
  let level = floor(hh);
  let f = hh - level;
  let aa = clamp(steep / nsh.scale, 0.0001, 0.9);
  var col = mix(sheet(level - 1.0), sheet(level), smoothstep(0.0, aa, f));

  let toLight = normalize(uniforms.light - p);
  let toward = dot(slope, toLight);
  // The sheet above, between here and the light, throws its shadow this way.
  let gap = (1.0 - f) / max(toward, 0.0008);
  let shadow = exp(-gap / 7.0) * smoothstep(-0.1, 0.55, toward / steep) * step(level, LEVELS - 1.5);
  col *= 1.0 - shadow * mix(0.26, 0.62, uniforms.night);
  // The cut edge that faces the light catches it.
  let rim = (1.0 - smoothstep(0.5, 1.7, f / steep)) * smoothstep(0.1, 0.9, -toward / steep);
  col += rim * mix(0.10, 0.16, uniforms.night) * (0.35 + col);
  // A second, dotted isobath halfway up each sheet, as charts draw the in-between depth.
  let half = abs(f - 0.5) / steep;
  let dotted = step(0.45, fract((p.x + p.y * 0.73) / 7.0));
  col = mix(col, sheet(level + 2.0), (1.0 - smoothstep(0.35, 0.95, half)) * dotted * 0.5 * step(level, LEVELS - 2.5));

  let quiet = (1.0 - smoothstep(0.05, 0.62, uv.x)) * uniforms.scrim + smoothstep(0.55, 1.0, uv.y) * 0.35 * uniforms.scrim;
  col = mix(col, uniforms.deep.rgb, clamp(quiet, 0.0, 0.86));
  col += (hash(floor(p * 2.0)) - 0.5) * 0.018;
  return vec4f(col, 1.0);
}`;

const COVER = /* wgsl */ `
struct Uniforms { deep: vec4f, mid: vec4f, shoal: vec4f, land: vec4f, seed: f32, kind: f32 }
${NOISE}
const LEVELS: f32 = 7.0;
fn shade(uv: vec2f) -> vec4f {
  let s = vec2f(uniforms.seed * 91.0, uniforms.seed * 37.0);
  let w = vec2f(fbm(uv * 2.3 + s), fbm(uv * 2.3 + s.yx + 9.0)) - 0.5;
  let q = uv + w * 0.62 - 0.5;
  var h = 0.0;
  let k = uniforms.kind;
  if (k < 0.5) { h = 1.02 - length(q * vec2f(1.0, 1.25) - vec2f(0.12, -0.06)) * 1.75; }
  else if (k < 1.5) { h = 0.5 + q.x * 0.95 + q.y * 0.75 + 0.1 * sin(q.y * 11.0); }
  else if (k < 2.5) { h = 1.04 - abs(length(q) - 0.27) * 2.9; }
  else if (k < 3.5) { h = 0.52 + 0.5 * sin(q.x * 7.5 + q.y * 3.0 + s.x); }
  else { h = 1.0 - min(length(q - vec2f(-0.2, 0.16)), length(q - vec2f(0.22, -0.2)) * 1.25) * 2.5; }
  h += (fbm(uv * 3.4 + s) - 0.5) * 0.3;
  let hh = clamp(h, 0.0, 0.999) * LEVELS;
  let px = 1.0 / (nsh.size.x * nsh.scale);
  let slope = vec2f(dpdx(hh), dpdy(hh)) / px;
  let steep = max(length(slope), 0.05);
  let level = floor(hh);
  let f = hh - level;
  let c = clamp(level / (LEVELS - 1.0), 0.0, 1.0);
  var col = mix(mix(uniforms.deep.rgb, uniforms.mid.rgb, smoothstep(0.0, 0.5, c)), uniforms.shoal.rgb, smoothstep(0.4, 0.86, c));
  col = mix(col, uniforms.land.rgb, step(LEVELS - 1.5, level));
  let below = clamp((level - 1.0) / (LEVELS - 1.0), 0.0, 1.0);
  let under = mix(mix(uniforms.deep.rgb, uniforms.mid.rgb, smoothstep(0.0, 0.5, below)), uniforms.shoal.rgb, smoothstep(0.4, 0.86, below));
  col = mix(under, col, smoothstep(0.0, clamp(steep * px, 0.0001, 0.9), f));
  let toward = dot(slope, normalize(vec2f(-0.6, -0.8)));
  let gap = (1.0 - f) / max(toward, 0.05);
  col *= 1.0 - exp(-gap / 0.05) * smoothstep(-0.1, 0.5, toward / steep) * 0.5 * step(level, LEVELS - 1.5);
  col += (1.0 - smoothstep(0.006, 0.022, f / steep)) * smoothstep(0.1, 0.9, -toward / steep) * smoothstep(1.5, 6.0, steep) * 0.13;
  return vec4f(col, 1.0);
}`;

const LAND = oklch(0.885, 0.092, 88);
const rgba = (v: RGB) => [v[0], v[1], v[2], 1] as const;

/** A record's artwork: always the same drawing for the same album, in its hue. */
export function Cover(props: { name: string; hue: number; size: number | "100%"; radius?: number; children?: JSX.Element }) {
  const seed = () => seedOf(props.name);
  const uniforms = () => {
    const h = okHue(props.hue);
    return {
      deep: rgba(oklch(0.25, 0.09, h)), mid: rgba(oklch(0.5, 0.15, h)), shoal: rgba(oklch(0.8, 0.12, h - 14)), land: rgba(LAND),
      seed: seed(), kind: Math.floor(seed() * 977) % 5,
    };
  };
  return (
    <Shader
      source={COVER}
      uniforms={uniforms()}
      style={{ width: props.size, aspectRatio: 1, borderRadius: props.radius ?? 3, overflow: "hidden", flexShrink: 0 }}
    >
      {props.children}
    </Shader>
  );
}

// --- The driver: one pass per spectrum frame, for everything the shader eases -------------------------------------
const SNAPSHOT = 0.105; // seconds between echoes
const COUNT = 24, SNAPS = 12;
const hist: number[][] = Array.from({ length: SNAPS }, () => new Array<number>(COUNT).fill(0));
const target = { center: [700, 160] as [number, number], radius: 60, light: null as [number, number] | null, scrim: 0.8 };
let eased: { deep: RGB; mid: RGB; shoal: RGB; land: RGB; center: [number, number]; light: [number, number]; radius: number; scrim: number } | null = null;
let last = 0, phase = 0, drop = 0, seen: string | undefined, clockAt = 0;
export const reliefStatus = signal<"waiting" | "drawn" | "refused">("waiting");

const field = computed(() => {
  const s = app.spectrum();
  const w = water(), id = current()?.id;
  const now = Date.now();
  const dt = Math.min(0.05, last ? (now - last) / 1000 : 0.016);
  last = now;
  clockAt += dt;
  // Echoes: the live spectrum first, then what it was, one snapshot further out each time.
  phase += dt / SNAPSHOT;
  if (phase >= 1) { phase %= 1; hist.pop(); hist.splice(1, 0, [...hist[0]!]); }
  const live = hist[0]!;
  for (let i = 0; i < COUNT; i++) {
    const j = i * 2, at = (k: number) => s[Math.max(0, Math.min(47, k))] ?? 0;
    const v = (at(j - 2) + at(j + 2)) * 0.14 + (at(j - 1) + at(j + 1)) * 0.22 + at(j) * 0.28;
    live[i] = v * (1.12 + (i / COUNT) * 1.1); // treble is quieter: lift it so the whole coast moves
  }
  const uni: number[][] = [];
  for (const snap of hist) for (let i = 0; i < COUNT; i += 4) uni.push([snap[i]!, snap[i + 1]!, snap[i + 2]!, snap[i + 3]!]);

  if (seen !== id) { if (seen !== undefined && !calm()) drop = 0.002; seen = id; }
  if (drop > 0) { drop += dt / 1.15; if (drop >= 1) drop = 0; }

  const lamp = target.light ?? [target.center[0] - 520, target.center[1] - 620];
  if (!eased) eased = { deep: [...w.deep], mid: [...w.mid], shoal: [...w.shoal], land: [...w.land], center: [...target.center], light: [lamp[0]!, lamp[1]!], radius: target.radius, scrim: target.scrim };
  const slow = 1 - Math.exp(-dt * 4.2), swift = 1 - Math.exp(-dt * 7);
  const to = (a: number[], b: readonly number[], k: number) => { for (let i = 0; i < a.length; i++) a[i]! += (b[i]! - a[i]!) * k; };
  to(eased.deep, w.deep, slow); to(eased.mid, w.mid, slow); to(eased.shoal, w.shoal, slow); to(eased.land, w.land, slow);
  to(eased.center, target.center, swift); to(eased.light, lamp, swift);
  eased.radius += (target.radius - eased.radius) * swift;
  eased.scrim += (target.scrim - eased.scrim) * swift;
  return {
    hist: uni, deep: rgba(eased.deep), mid: rgba(eased.mid), shoal: rgba(eased.shoal), land: rgba(eased.land),
    center: [eased.center[0], eased.center[1]] as const, light: [eased.light[0], eased.light[1]] as const,
    phase, radius: eased.radius, scrim: eased.scrim,
    drop: drop > 0 ? 1 - Math.pow(1 - drop, 2) : 0,
    seed: 0.37, night: (w.deep[0] + w.deep[1] + w.deep[2]) / 3 < 0.5 ? 1 : 0,
  };
});

/** Where the island sits; the driver eases there. */
export function placeIsland(center: [number, number], radius: number, scrim: number) { target.center = center; target.radius = radius; target.scrim = scrim; }

export function Relief(props: { children?: JSX.Element }) {
  return (
    <Shader
      testID="relief"
      source={RELIEF}
      uniforms={field()}
      onReady={() => reliefStatus.set("drawn")}
      onError={({ message }) => { console.warn("relief:", message); reliefStatus.set("refused"); }}
      onMouseMove={(e) => { target.light = [e.position.x, e.position.y]; }}
      onMouseLeave={() => { target.light = null; }}
      style={{ flex: 1, overflow: "hidden" }}
    >
      {props.children}
    </Shader>
  );
}
