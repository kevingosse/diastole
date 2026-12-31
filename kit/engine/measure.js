// Sizes, positions and computed styles. The engine works on its own thread, so the first question after a change makes the
// script wait until the engine has caught up. Everything asked until the next change comes from here.
import { settle } from "./select.js";

const native = globalThis.__dia;
let answers = new Map();

/** Something changed: what we know about sizes may be wrong now. Also called when a new event or frame begins. */
export function wrote() {
  if (answers.size) answers = new Map();
}

const NOTHING = { left: 0, top: 0, right: 0, bottom: 0, x: 0, y: 0, width: 0, height: 0 };

export function measure(node) {
  settle();
  let known = answers.get(node);
  if (known) return known;
  const n = node.id ? native.measure(node.id) : null;
  if (!n) known = { rect: NOTHING, clientWidth: 0, clientHeight: 0, offsetWidth: 0, offsetHeight: 0, scrollWidth: 0, scrollHeight: 0, scrollLeft: 0, scrollTop: 0, naturalWidth: 0, naturalHeight: 0 };
  else known = {
    rect: { x: n[0], y: n[1], width: n[2], height: n[3], left: n[0], top: n[1], right: n[0] + n[2], bottom: n[1] + n[3] },
    clientWidth: n[4], clientHeight: n[5], offsetWidth: n[6], offsetHeight: n[7], scrollWidth: n[8], scrollHeight: n[9], scrollLeft: n[10], scrollTop: n[11], naturalWidth: n[12], naturalHeight: n[13],
  };
  answers.set(node, known);
  return known;
}

/** `getComputedStyle(node).paddingTop` and so on: whatever property is asked for, as text. */
export function computedStyle(node) {
  return new Proxy({}, {
    get(_, name) {
      if (typeof name !== "string") return undefined;
      if (name === "zoom") return "1";
      if (name === "getPropertyValue") return (property) => native.style(node.id, property);
      return node.id ? native.style(node.id, name.replace(/[A-Z]/g, (letter) => `-${letter.toLowerCase()}`)) : "";
    },
  });
}
