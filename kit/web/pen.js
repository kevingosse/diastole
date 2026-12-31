// Finds out whether a drawing is still the same, without looking at pixels: turns everything that a canvas is told into one
// number. It has the canvas API that kit/types/dom.d.ts lists.

const SHAPES = ["moveTo", "lineTo", "closePath", "quadraticCurveTo", "bezierCurveTo", "arc", "arcTo", "ellipse", "rect", "roundRect"];
/** These leave no trace outside of the drawing, or only until the next one. */
const DRAWS = [...SHAPES, "beginPath", "clip", "fill", "stroke", "clearRect", "fillRect", "strokeRect", "fillText", "strokeText"];
const SETS = ["translate", "rotate", "scale", "transform", "setTransform", "resetTransform", "setLineDash"];
const GRADIENTS = ["createLinearGradient", "createRadialGradient", "createConicGradient"];
/** Every property, as a new drawing finds it. */
const START = {
  globalAlpha: 1, globalCompositeOperation: "source-over", fillStyle: "#000", strokeStyle: "#000",
  lineWidth: 1, lineCap: "butt", lineJoin: "miter", miterLimit: 10, lineDashOffset: 0,
  shadowBlur: 0, shadowColor: "rgba(0, 0, 0, 0)", shadowOffsetX: 0, shadowOffsetY: 0,
  font: "10px sans-serif", textAlign: "start", textBaseline: "alphabetic", letterSpacing: "0px",
};

/** Numbers for gradients and paths: from what they contain, or a new one if that isn't known. */
const contents = new WeakMap();
let unknown = 0;

function mix(sum, value) {
  switch (typeof value) {
    case "number": return stir(sum, Math.round(value * 4096));  // nobody sees less
    case "string": {
      for (let i = 0; i < value.length; i++) sum = Math.imul(sum ^ value.charCodeAt(i), 0x01000193);
      return stir(sum, value.length);
    }
    case "boolean": return stir(sum, value ? 7 : 11);
    case "object": {
      if (!value) return stir(sum, 13);
      if (Array.isArray(value)) return value.reduce(mix, stir(sum, value.length));
      if (!contents.has(value)) contents.set(value, stir(17, ++unknown));
      return stir(sum, contents.get(value));
    }
  }
  return stir(sum, 19);
}
function stir(sum, number) {
  sum = Math.imul(sum ^ number, 0x9e3779b1);
  return sum ^ (sum >>> 15);
}

/** Stands in for the canvas's context `g` during one drawing. */
export class Pen {
  constructor(g) { this.g = g; this.sum = 0; this.saved = 0; this.draws = true; }
  /** Returns the number for what `draw` does. It only appears on the canvas if `visible`. */
  follow(draw, visible) {
    const { g } = this;
    this.sum = this.saved = 0;
    this.draws = visible;
    if (visible) { draw(this); return this.sum; }
    g.save();
    for (const name in START) g[name] = START[name];
    g.setLineDash([]);
    try { draw(this); } finally { while (this.saved-- >= 0) g.restore(); }
    return this.sum;
  }
  save() { this.sum = stir(this.sum, 23); this.saved++; this.g.save(); }
  restore() { this.sum = stir(this.sum, 29); if (this.saved > 0) { this.saved--; this.g.restore(); } }
  measureText(text) { return this.g.measureText(text); }
}
let number = 31;
const define = (names, make) => { for (const name of names) Object.defineProperty(Pen.prototype, name, make(name, number++)); };
define(DRAWS, (name, n) => ({ value(...values) { this.sum = values.reduce(mix, stir(this.sum, n)); if (this.draws) this.g[name](...values); } }));
define(SETS, (name, n) => ({ value(...values) { this.sum = values.reduce(mix, stir(this.sum, n)); this.g[name](...values); } }));
define(Object.keys(START), (name, n) => ({ get() { return this.g[name]; }, set(value) { this.sum = mix(stir(this.sum, n), value); this.g[name] = value; } }));
define(GRADIENTS, (name, n) => ({ value(...values) {
  const gradient = this.g[name](...values), add = gradient.addColorStop;
  contents.set(gradient, values.reduce(mix, n));
  gradient.addColorStop = (at, color) => { contents.set(gradient, mix(mix(contents.get(gradient), at), color)); add.call(gradient, at, color); };
  return gradient;
} }));

const NativePath = Path2D;
/** A path that knows what's in it. */
window.Path2D = class Path2D extends NativePath {
  constructor(from) { super(from); contents.set(this, from === undefined ? 37 : mix(37, from)); }
};
for (const name of [...SHAPES, "addPath"]) {
  const real = NativePath.prototype[name], n = number++;
  window.Path2D.prototype[name] = function (...values) { contents.set(this, values.reduce(mix, stir(contents.get(this), n))); real.apply(this, values); };
}
