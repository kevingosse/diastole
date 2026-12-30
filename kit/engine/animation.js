// `element.animate()`, as far as Svelte's transitions use it: keyframes at equal distances, linear, kept at the end.
// The engine plays them. When they're over is known here as well, so nobody has to report back.
import { now } from "./clock.js";
import { wrote } from "./measure.js";

const native = globalThis.__dia;
const running = new Set();
let ids = 0;

export class Animation {
  constructor(node, keyframes, { duration = 0 } = {}) {
    this.node = node;
    this.id = ++ids;
    this.start = now();
    this.duration = duration;
    this.playState = "running";
    this.onfinish = null;
    this.effect = { target: node };
    this.shown = keyframes.length > 0 && node.id !== 0;
    if (this.shown) {
      wrote();
      native.animate(node.id, this.id, this.start, duration, keyframes.map(declarations));
    }
    running.add(this);
    this.timer = setTimeout(() => {
      this.playState = "finished";
      if (!this.shown) running.delete(this);
      this.onfinish?.();
    }, duration);
  }
  get currentTime() { return this.playState === "idle" ? null : Math.min(now() - this.start, this.duration); }
  cancel() {
    clearTimeout(this.timer);
    running.delete(this);
    this.playState = "idle";
    if (this.shown && this.node.id) { wrote(); native.cancel(this.node.id, this.id); }
    this.shown = false;
  }
}

const names = new Map();
/** { strokeDasharray: "4 2" } becomes "stroke-dasharray: 4 2". */
function declarations(keyframe) {
  let text = "";
  for (const key in keyframe) {
    let name = names.get(key);
    if (!name) names.set(key, (name = key.startsWith("--") ? key : key.replace(/[A-Z]/g, (letter) => `-${letter.toLowerCase()}`)));
    text += `${name}: ${keyframe[key]}; `;
  }
  return text;
}

export const animationsOf = (node) => [...running].filter((a) => a.node === node && a.shown);
