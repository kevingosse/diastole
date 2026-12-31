// Turns what the engine reports into events, the way browsers would, and tells the engine which kinds anybody wants.
import { guarded } from "./clock.js";
import { measure, wrote } from "./measure.js";
import * as choice from "./select.js";
import { nodes, root, windows } from "./tree.js";

const native = globalThis.__dia;

// Listening to any of these makes the engine report that group.
const DOWN = 1, MOVE = 2, UP = 4, WHEEL = 8, KEY = 16, SCROLL = 32, FOCUS = 64, MOTION = 128, EDIT = 256;
const GROUPS = {
  pointerdown: DOWN, mousedown: DOWN, pointerup: UP, mouseup: UP,
  // A click is a press and a release in the same place.
  click: DOWN | UP, dblclick: DOWN | UP, auxclick: DOWN | UP, contextmenu: DOWN | UP,
  pointermove: MOVE, mousemove: MOVE, pointerenter: MOVE, pointerleave: MOVE, pointerover: MOVE, pointerout: MOVE, mouseenter: MOVE, mouseleave: MOVE, mouseover: MOVE, mouseout: MOVE,
  wheel: WHEEL, keydown: KEY, keyup: KEY, scroll: SCROLL, scrollend: SCROLL, focus: FOCUS, blur: FOCUS, focusin: FOCUS, focusout: FOCUS,
  animationstart: MOTION, animationend: MOTION, animationiteration: MOTION, transitionstart: MOTION, transitionend: MOTION, beforeinput: EDIT,
};
const counts = {};
let wanted = 0;
/** Called for elements in the document only. */
export function listenersChanged(type, by) {
  counts[type] = (counts[type] ?? 0) + by;
  let bits = 0;
  for (const name in counts) if (counts[name] > 0) bits |= GROUPS[name] ?? 0;
  if (bits !== wanted) native.wants((wanted = bits));
}

class Event {
  target = null; currentTarget = null; defaultPrevented = false; stopped = false; timeStamp = performance.now();
  constructor(type, fields) {
    this.type = type;
    if (fields) Object.assign(this, fields);
  }
  preventDefault() { this.defaultPrevented = true; }
  stopPropagation() { this.stopped = true; }
  stopImmediatePropagation() { this.stopped = true; }
  // From inside the border.
  get offsetX() { return this.clientX - measure(this.target).rect.x - borderOf(this.target, "left"); }
  get offsetY() { return this.clientY - measure(this.target).rect.y - borderOf(this.target, "top"); }
}
const borderOf = (node, side) => (node.id && parseFloat(native.style(node.id, `border-${side}-width`))) || 0;
globalThis.Event = globalThis.CustomEvent = Event;

const DOES_NOT_BUBBLE = new Set(["pointerenter", "pointerleave", "mouseenter", "mouseleave", "focus", "blur", "scroll", "scrollend"]);

/** @returns whether the default action may happen */
export function dispatch(node, type, fields) {
  if (!counts[type] || !node) return true;
  const event = new Event(type, fields), path = [];
  for (let n = node; n; n = n.parent) if (n.listeners?.[type]) path.push(n);
  for (const w of windows) if (w.listeners?.[type]) path.push(w);
  event.target = node;
  for (let i = path.length - 1; i >= 0 && !event.stopped; i--) call(path[i], event, true);
  for (let i = 0; i < path.length && !event.stopped; i++) if (path[i] === node || !DOES_NOT_BUBBLE.has(type)) call(path[i], event, false);
  return !event.defaultPrevented;
}
function call(node, event, capture) {
  event.currentTarget = node;
  for (const listener of node.listeners[event.type]) if (listener.capture === capture) guarded(() => listener.handler.call(node, event));
}

// ---- the pointer
let over = null, pressed = null, lastX = 0, lastY = 0;

const mouse = (p, extra) => ({
  clientX: p.x, clientY: p.y, x: p.x, y: p.y, pageX: p.x, pageY: p.y, movementX: p.x - lastX, movementY: p.y - lastY, button: p.button, buttons: p.buttons, detail: 0,
  ctrlKey: (p.mods & 1) !== 0, shiftKey: (p.mods & 2) !== 0, altKey: (p.mods & 4) !== 0, metaKey: (p.mods & 8) !== 0,
  pointerId: 1, pointerType: p.touch ? "touch" : "mouse", isPrimary: true, pressure: p.buttons ? 0.5 : 0, relatedTarget: null, ...extra,
});
const both = (node, name, fields) => { const allowed = dispatch(node, `pointer${name}`, fields); return dispatch(node, `mouse${name}`, fields) && allowed; };

function moveOver(node, p) {
  if (node === over) return;
  const from = over;
  over = node;
  const common = sharedParent(from, node);
  if (from) both(from, "out", mouse(p, { relatedTarget: node }));
  for (let n = from; n && n !== common; n = n.parent) both(n, "leave", mouse(p, { relatedTarget: node }));
  if (node) both(node, "over", mouse(p, { relatedTarget: from }));
  const entered = [];
  for (let n = node; n && n !== common; n = n.parent) entered.unshift(n);
  for (const n of entered) both(n, "enter", mouse(p, { relatedTarget: from }));
}
function sharedParent(a, b) {
  for (let n = a; n; n = n.parent) if (n.contains(b)) return n;
  return null;
}

/** One report about the pointer. `target` is what's under it, or what captured it. @returns whether the default may happen */
export function pointer(kind, target, p) {
  wrote();
  const node = elementOf(nodes[target]);
  let allowed = true;
  if (choice.inList(node)) {
    moveOver(null, p);
    if (kind === "up" || kind === "cancel") pressed = null;
    choice.listPointer(kind, node, p);
    [lastX, lastY] = [p.x, p.y];
    return kind !== "down"; // the focus stays where it is
  }
  const closed = kind === "down" || kind === "wheel" ? choice.close() : null;
  if (kind !== "leave") moveOver(node, p);
  switch (kind) {
    case "move": both(node, "move", mouse(p)); break;
    case "down":
      pressed = node;
      allowed = both(node, "down", mouse(p, { detail: p.clicks }));
      if (allowed && p.button === 0 && node?.name === "select") choice.pressed(node, closed);
      break;
    case "up": {
      both(node, "up", mouse(p, { detail: p.clicks }));
      const clicked = pressed && sharedParent(pressed, node);
      pressed = null;
      if (!clicked || disabled(clicked)) break;
      if (p.button === 0) {
        allowed = dispatch(clicked, "click", mouse(p, { detail: p.clicks }));
        if (p.clicks === 2) dispatch(clicked, "dblclick", mouse(p, { detail: 2 }));
      } else {
        dispatch(clicked, "auxclick", mouse(p));
        if (p.button === 2) dispatch(clicked, "contextmenu", mouse(p));
      }
      break;
    }
    case "cancel": pressed = null; dispatch(node, "pointercancel", mouse(p)); break;
    case "leave": moveOver(null, p); break;
    case "wheel": allowed = dispatch(node, "wheel", mouse(p, { deltaX: p.dx, deltaY: p.dy, deltaMode: 0 })); break;
  }
  lastX = p.x;
  lastY = p.y;
  return allowed;
}
const elementOf = (node) => (node?.type === "text" ? node.parent : node);
/** Whether it is in a control that can't be used. */
function disabled(node) {
  for (; node; node = node.parent) if (/^(button|input|select|textarea)$/.test(node.name) && choice.isOff(node)) return true;
  return false;
}

// ---- everything else
export function key(kind, target, k) {
  wrote();
  if (choice.isOpen()) return choice.openKey(kind, k);
  const node = nodes[target] ?? root;
  const allowed = dispatch(node, kind === "down" ? "keydown" : "keyup", {
    key: k.key, code: k.code, repeat: k.repeat, isComposing: false,
    ctrlKey: (k.mods & 1) !== 0, shiftKey: (k.mods & 2) !== 0, altKey: (k.mods & 4) !== 0, metaKey: (k.mods & 8) !== 0,
  });
  return allowed && !(kind === "down" && node.name === "select" && choice.closedKey(node, k));
}
/** Enter or space on a focused button. */
export function press(target) {
  const node = nodes[target];
  if (!node || disabled(node)) return;
  const { rect } = measure(node);
  dispatch(node, "click", mouse({ x: rect.x + rect.width / 2, y: rect.y + rect.height / 2, button: 0, buttons: 0, mods: 0 }));
}
export function focus(from, to) {
  wrote();
  const old = nodes[from], node = nodes[to];
  if (choice.isOpenFor(old)) choice.close();
  if (old) { dispatch(old, "blur", { relatedTarget: node ?? null }); dispatch(old, "focusout", { relatedTarget: node ?? null }); }
  if (node) { dispatch(node, "focus", { relatedTarget: old ?? null }); dispatch(node, "focusin", { relatedTarget: old ?? null }); }
}

/** The user changed a field. */
export function edited(target, field, { data = null, inputType = "insertText", final = false } = {}) {
  wrote();
  const node = nodes[target];
  if (!node) return;
  node.field = field;
  node.selection = [field.start, field.end];
  const { bound } = node;
  if (!final) {
    if (bound?.value) guarded(bound.value);
    if (bound?.checked) guarded(() => bound.checked(field.checked));
    // The user's click has made up the mind of a half-checked box.
    if (node.attributes?.indeterminate !== undefined && node.attributes.type === "checkbox") {
      delete node.attributes.indeterminate;
      if (bound?.indeterminate) guarded(() => bound.indeterminate(false));
    }
    dispatch(node, "input", { data, inputType });
  } else dispatch(node, "change");
}
/** The caret moved, or something was selected. */
export function selected(target, start, end) { if (nodes[target]) nodes[target].selection = [start, end]; }
/** Enter in a field of a form. */
export function submit(target) {
  for (let n = nodes[target]; n; n = n.parent) if (n.name === "form") return void dispatch(n, "submit");
}
export function scrolled(target, top, left) {
  wrote();
  const node = nodes[target];
  if (!node) return;
  node.told = { scrollLeft: left, scrollTop: top };
  if (node.bound?.scrollTop) guarded(() => node.bound.scrollTop(top));
  if (node.bound?.scrollLeft) guarded(() => node.bound.scrollLeft(left));
  dispatch(node, "scroll");
}
export function motion(type, target, name, seconds) {
  const node = nodes[target];
  if (node) dispatch(node, type, { animationName: name, propertyName: name, elapsedTime: seconds });
}
/** The size of an element with `bind:clientWidth` or the like changed. */
export function resized(target, clientWidth, clientHeight, offsetWidth, offsetHeight, width, height) {
  const node = nodes[target], bound = node?.bound;
  if (!node) return;
  node.size = { clientWidth, clientHeight };
  if (node.resized) guarded(node.resized);
  if (!bound) return;
  const values = { clientWidth, clientHeight, offsetWidth, offsetHeight, contentRect: { width, height } };
  for (const name in values) if (bound[name]) guarded(() => bound[name](values[name]));
}
/** The window got the keyboard, or lost it. What had the focus keeps it, but hears of this too. */
export function windowActive(on, focused) {
  wrote();
  choice.close();
  const type = on ? "focus" : "blur", bubbling = on ? "focusin" : "focusout";
  const field = () => { for (const name of [type, bubbling]) dispatch(nodes[focused], name, { relatedTarget: null }); };
  if (!on) field();
  for (const w of windows) if (w.listeners?.[type]) {
    const event = new Event(type, { target: w });
    call(w, event, true);
    call(w, event, false);
  }
  if (on) field();
}
/** What `<svelte:window bind:innerWidth>` and the like show. The first report comes before the UI starts. */
export const windowSize = { innerWidth: 0, innerHeight: 0, outerWidth: 0, outerHeight: 0, devicePixelRatio: 1 };
export function windowResized(innerWidth, innerHeight, devicePixelRatio) {
  wrote();
  choice.close();
  Object.assign(windowSize, { innerWidth, innerHeight, outerWidth: innerWidth, outerHeight: innerHeight, devicePixelRatio });
  for (const { bound } of windows) for (const name in bound) if (name in windowSize) guarded(() => bound[name](windowSize[name]));
  dispatch(root, "resize");
}
