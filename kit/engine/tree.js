// The document as the script sees it. The engine owns the real one. This half answers Svelte's questions about parents,
// siblings and attributes, passes every change on, and is what `bind:this` gives to a UI.
//
// A node has a twin in the engine only while it's in the document. New subtrees are built here and sent in one go when
// they're inserted. Removing one frees its twins.
import { untrack } from "svelte";
import { animation, transition } from "svelte/internal/client";
import { createRenderer } from "svelte/renderer";
import { Animation, animationsOf } from "./animation.js";
import { listenersChanged, windowSize } from "./events.js";
import { bindValue, clean } from "./field.js";
import { computedStyle, measure, wrote } from "./measure.js";
import * as choice from "./select.js";

const native = globalThis.__dia;
const HOW = ["smooth", "instant"], WHERE = ["start", "center", "end", "nearest"];
const TRANSITION_IN = 1, TRANSITION_OUT = 2, TRANSITION_GLOBAL = 4;

/** Nodes by engine id. 0 is nothing, 1 is the window's root element. */
export const nodes = [null];
const spare = [];

export class Node {
  constructor(type, name, data) {
    this.type = type;
    this.name = name;
    this.data = data;
    this.id = 0;
    this.parent = this.first = this.last = this.previous = this.next = null;
    this.attributes = null;
    this.listeners = null;
    /** Callbacks of `bind:`, by property. */
    this.bound = null;
    /** Declarations that Svelte's transitions put on top of the style attribute. */
    this.extra = null;
    /** Text fields: from where to where. Without it, the caret is at the end. */
    this.selection = null;
  }

  // What Svelte's transitions and UIs use.
  get style() { return new Style(this); }
  get inert() { return this.attributes?.inert !== undefined; }
  set inert(on) { if (on) setAttribute(this, "inert", ""); else removeAttribute(this, "inert"); }
  animate(keyframes, options) { return new Animation(this, keyframes, options); }
  getAnimations() { return animationsOf(this); }
  dispatchEvent(event) {
    event.target = event.currentTarget = this;
    for (const { handler } of this.listeners?.[event.type] ?? []) handler.call(this, event);
    return true;
  }

  get tagName() { return this.name.toUpperCase(); }
  get localName() { return this.name; }
  get parentElement() { return this.parent; }
  get isConnected() { return this.id !== 0; }
  get currentCSSZoom() { return 1; }
  getBoundingClientRect() { return measure(this).rect; }
  get clientWidth() { return measure(this).clientWidth; }
  get clientHeight() { return measure(this).clientHeight; }
  get offsetWidth() { return measure(this).offsetWidth; }
  get offsetHeight() { return measure(this).offsetHeight; }
  get scrollWidth() { return measure(this).scrollWidth; }
  get scrollHeight() { return measure(this).scrollHeight; }
  get scrollTop() { return measure(this).scrollTop; }
  set scrollTop(y) { this.scrollTo({ top: y }); }
  get scrollLeft() { return measure(this).scrollLeft; }
  set scrollLeft(x) { this.scrollTo({ left: x }); }
  get naturalWidth() { return measure(this).naturalWidth; }
  get naturalHeight() { return measure(this).naturalHeight; }
  scrollTo(x, y) {
    const to = typeof x === "object" ? x : { left: x, top: y };
    if (this.id) { wrote(); native.scroll(this.id, to.left ?? NaN, to.top ?? NaN, HOW.indexOf(to.behavior) + 1); }
  }
  scrollBy(by) { this.scrollTo({ left: this.scrollLeft + (by.left ?? 0), top: this.scrollTop + (by.top ?? 0), behavior: by.behavior }); }
  scrollIntoView(options) {
    const { block = "start", inline = "nearest", behavior } = typeof options === "object" ? options : { block: options === false ? "end" : "start" };
    if (this.id) { wrote(); native.reveal(this.id, WHERE.indexOf(block) + 4 * WHERE.indexOf(inline), HOW.indexOf(behavior) + 1); }
  }
  focus(options) { if (this.id) native.focus(this.id, options?.preventScroll === true); }
  blur() { if (this.id) native.blur(this.id); }
  contains(other) { for (; other; other = other.parent) if (other === this) return true; return false; }
  setPointerCapture() { native.capture(this.id); }
  releasePointerCapture() { native.capture(0); }
  hasPointerCapture() { return this.id !== 0 && native.captured() === this.id; }

  // Form fields. The engine edits the text; what it last reported is in `field`.
  get value() { return this.name === "select" ? choice.selectValue(this) : this.name === "option" ? choice.optionText(this) : clean(this, this.field?.value ?? this.attributes?.value ?? ""); }
  set value(text) { if (this.name === "select") choice.chooseValue(this, text); else setAttribute(this, "value", text); }
  get selectedIndex() { return this.name === "select" ? choice.selectIndex(this) : undefined; }
  set selectedIndex(index) { if (this.name === "select") choice.chooseIndex(this, index); }
  get valueAsNumber() { return this.value === "" ? NaN : Number(this.value); }
  get checked() { return this.field?.checked ?? this.attributes?.checked !== undefined; }
  set checked(on) { if (on) setAttribute(this, "checked", ""); else removeAttribute(this, "checked"); }
  get indeterminate() { return this.attributes?.indeterminate !== undefined; }
  set indeterminate(on) { if (on) setAttribute(this, "indeterminate", ""); else removeAttribute(this, "indeterminate"); }
  get selectionStart() { return hasCaret(this) ? this.selection?.[0] ?? this.value.length : null; }
  get selectionEnd() { return hasCaret(this) ? this.selection?.[1] ?? this.value.length : null; }
  select() {
    select(this, 0, this.value.length);
    this.focus();
  }
  setSelectionRange(start, end) { if (hasCaret(this)) select(this, start, end); }
  getTotalLength() { return native.pathLength(this.id); }
}

/** Whether a script may know where the caret is. In browsers, fields for numbers and addresses keep it to themselves. */
const hasCaret = (node) => node.name === "textarea" || (node.name === "input" && /^(text|search|url|tel|password)$/.test(node.attributes?.type ?? "text"));
function select(node, start, end) {
  const to = Math.min(end ?? 0, node.value.length), from = Math.min(start ?? 0, to);
  node.selection = [from, to];
  if (node.id) native.select(node.id, from, to);
}

/** `element.style`, as far as Svelte's transitions use it. */
class Style {
  constructor(node) { this.node = node; }
}
for (const name of ["position", "width", "height", "transform", "overflow"]) Object.defineProperty(Style.prototype, name, {
  get() { return this.node.extra?.[name] ?? ""; },
  set(value) {
    const { node } = this;
    if ((node.extra?.[name] ?? "") === value) return;
    node.extra = { ...node.extra, [name]: value };
    sendStyle(node);
  },
});

function sendStyle(node) {
  if (!node.id) return;
  const extra = Object.entries(node.extra ?? {}).filter(([, value]) => value !== "").map(([name, value]) => `${name}: ${value}`).join("; ");
  wrote();
  native.set(node.id, "style", extra ? `${node.attributes?.style ?? ""}; ${extra}` : node.attributes?.style ?? "");
}

export const root = new Node("element", "root", null);
root.id = 1;
nodes.push(root);
/** Every `<svelte:window>` in the document. Events end up here after the root. The engine doesn't know these. */
export const windows = new Set();

export const newId = () => spare.pop() ?? nodes.push(null) - 1;
export const giveBack = (id) => void spare.push(id);

/** The next node that the engine knows as well. */
function known(node) {
  while (node && !node.id) node = node.next;
  return node ? node.id : 0;
}

/** How many elements there are, the most there have been, and whom to tell when hardly any are left. */
export const population = { now: 0, most: 0, onfall: null };
const isCounted = (node) => node.type === "element" && !/^(dia-|option$|optgroup$)/.test(node.name);

/** What's in these stays on this side, see select.js. */
const HOLDS_OPTIONS = new Set(["select", "optgroup", "option"]);

function countListeners(node, by) {
  for (const type in node.listeners) if (node.listeners[type].length) listenersChanged(type, by * node.listeners[type].length);
}

export function show(node, parent, before) {
  if (node.type === "comment") return;
  if (node.listeners) countListeners(node, 1);
  if (node.name === "dia-window") return void windows.add(node);
  const id = newId();
  node.id = id;
  nodes[id] = node;
  if (node.type === "text") return void native.text(id, parent, before, node.data);
  if (isCounted(node)) population.most = Math.max(population.most, ++population.now);
  native.element(id, parent, before, node.name);
  for (const name in node.attributes) if (name !== "style") native.set(id, name, node.attributes[name]);
  if (node.extra) sendStyle(node);
  else if (node.attributes?.style) native.set(id, "style", node.attributes.style);
  if (node.selection) native.select(id, ...node.selection);
  if (node.bound) observe(node);
  if (node.name === "select") choice.shown(node);
  else for (let child = node.first; child; child = child.next) show(child, id, 0);
}

const isShown = (node) => node.id !== 0 || windows.has(node);

export function hide(node) {
  if (!isShown(node)) return;
  if (node.id) native.remove(node.id);
  forget(node);
  if (population.now <= population.most / 4) population.onfall?.();
}
function forget(node) {
  if (isShown(node) && node.listeners) countListeners(node, -1);
  if (node.id && node.name === "select") choice.hidden(node);
  if (node.id) { nodes[node.id] = null; spare.push(node.id); node.id = 0; if (isCounted(node)) population.now--; }
  else windows.delete(node);
  for (let child = node.first; child; child = child.next) forget(child);
}

export function unlink(node) {
  const { parent, previous, next } = node;
  if (previous) previous.next = next; else parent.first = next;
  if (next) next.previous = previous; else parent.last = previous;
  node.parent = node.previous = node.next = null;
}

export function insert(parent, node, anchor) {
  if (node.type === "fragment") {
    for (let child = node.first; child; ) { const { next } = child; insert(parent, child, anchor); child = next; }
    return;
  }
  if (node.parent) unlink(node);
  node.parent = parent;
  node.next = anchor;
  node.previous = anchor ? anchor.previous : parent.last;
  if (node.previous) node.previous.next = node; else parent.first = node;
  if (anchor) anchor.previous = node; else parent.last = node;
  if (HOLDS_OPTIONS.has(parent.name)) return choice.changed(parent, true);
  // The text in a text area is what it starts with, without a line break right after the tag. The caret is before it.
  if (parent.name === "textarea" && node.type === "text" && parent.attributes?.value === undefined) {
    setAttribute(parent, "value", node.data.replace(/^\n/, ""));
    select(parent, 0, 0);
  }
  wrote();
  if (!parent.id) hide(node); // parked in a fragment
  else if (node.id) native.move(node.id, parent.id, known(anchor));
  else if (!windows.has(node)) show(node, parent.id, known(anchor));
}

/** `false` means "without it", except where the text "false" has a meaning of its own. */
function attributeText(name, value) {
  if (value === null || value === undefined) return null;
  if (typeof value !== "boolean") return String(value);
  if (name.startsWith("aria-") || name === "draggable" || name === "spellcheck") return String(value);
  return value ? "" : null;
}

export function setAttribute(node, name, value) {
  if (typeof value === "function") return hook(node, name, value);
  // The binding writes back what a scroll event has just told it. By now the list may have moved on, so that isn't a wish.
  if (name.startsWith("dia-set:")) return void (value !== undefined && node.id && node.told?.[name.slice(8)] !== value && node[name.slice(8)] !== value && (node[name.slice(8)] = value));
  if (name === "value" && node.name === "select") return choice.wish(node, value);
  let text = attributeText(name, value);
  if (text === null) return removeAttribute(node, name);
  if (name === "value" && node.attributes?.type === "number") text = clean(node, text);
  if (HOLDS_OPTIONS.has(node.name) && node.name !== "select") return setOption(node, name, value, text);
  if (name === "value" && node.value !== text) node.selection = null;
  if (name === "value" && node.field) node.field.value = text;
  if (name === "checked" && node.field) node.field.checked = true;
  // Values typed by the user don't show up in `attributes`, so these two are always sent.
  if (node.attributes?.[name] === text && name !== "value" && name !== "checked") return;
  (node.attributes ??= {})[name] = text;
  if (!node.id) return;
  if (name === "style" && node.extra) return sendStyle(node);
  wrote();
  native.set(node.id, name, text);
}

function setOption(node, name, value, text) {
  if (name === "value" && typeof value !== "string") node.raw = [value];
  if (node.attributes?.[name] === text) return;
  (node.attributes ??= {})[name] = text;
  if (name === "selected") choice.preselected(node, true); else choice.changed(node, name === "value");
}

export function removeAttribute(node, name) {
  if (name === "checked" && node.field) node.field.checked = false;
  if (node.attributes?.[name] === undefined && name !== "checked") return;
  if (node.attributes) delete node.attributes[name];
  if (HOLDS_OPTIONS.has(node.name) && node.name !== "select") { if (name === "selected") choice.preselected(node, false); else choice.changed(node, false); }
  if (!node.id) return;
  if (name === "style" && node.extra) return sendStyle(node);
  wrote();
  native.unset(node.id, name);
}

/** The attributes that src/compile/engine.mjs writes in place of directives. Their values are functions. */
function hook(node, name, value) {
  const [kind, detail] = name.split(":");
  switch (kind) {
    // Called while Svelte builds the block the element belongs to, the same moment as its own directives.
    case "dia-transition": {
      const flags = (detail !== "out" ? TRANSITION_IN : 0) | (detail !== "in" ? TRANSITION_OUT : 0);
      return transition(flags | (name.endsWith(":global") ? TRANSITION_GLOBAL : 0), node, () => value()[0], () => value()[1]);
    }
    case "dia-animate": return animation(node, () => value()[0], () => value()[1]);
    case "dia-select": return choice.bindSelect(node, ...value());
    case "dia-value": return choice.bindOption(node, value);
    case "dia-bind":
      if (detail === "value") return bindValue(node, ...value());
      (node.bound ??= {})[detail] = value;
      if (node.id) observe(node);
      if (node.name === "dia-window" && detail in windowSize) untrack(() => value(windowSize[detail]));
  }
}

const SIZES = new Set(["clientWidth", "clientHeight", "offsetWidth", "offsetHeight", "contentRect", "scrollTop", "scrollLeft"]);
function observe(node) {
  if (Object.keys(node.bound).some((name) => SIZES.has(name))) native.observe(node.id);
}

export function addEventListener(node, type, handler, options) {
  ((node.listeners ??= {})[type] ??= []).push({ handler, capture: options?.capture === true });
  if (isShown(node)) listenersChanged(type, 1);
}
function removeEventListener(node, type, handler, options) {
  const list = node.listeners?.[type], at = list?.findIndex((l) => l.handler === handler && l.capture === (options?.capture === true)) ?? -1;
  if (at < 0) return;
  node.listeners[type] = list.toSpliced(at, 1);
  if (isShown(node)) listenersChanged(type, -1);
}

export const renderer = createRenderer({
  createFragment: () => new Node("fragment", "", null),
  createElement: (name) => new Node("element", name, null),
  createText: (data) => new Node("text", "", data),
  createComment: (data) => new Node("comment", "", data),
  getNodeType: (node) => node.type,
  getText: (node) => node.data,
  setText(node, text) {
    if (node.data === text) return;
    node.data = text;
    if (node.id) { wrote(); native.data(node.id, text); } else if (HOLDS_OPTIONS.has(node.parent?.name)) choice.changed(node.parent, false);
  },
  getAttribute: (node, name) => node.attributes?.[name] ?? null,
  hasAttribute: (node, name) => node.attributes?.[name] !== undefined,
  setAttribute, removeAttribute,
  getParent: (node) => node.parent,
  getFirstChild: (node) => node.first,
  getLastChild: (node) => node.last,
  getNextSibling: (node) => node.next,
  insert,
  remove(node) {
    const { parent } = node;
    if (parent) unlink(node);
    if (HOLDS_OPTIONS.has(parent?.name)) choice.changed(parent, true);
    wrote();
    hide(node);
  },
  addEventListener, removeEventListener,
});
export default renderer;

globalThis.getComputedStyle = computedStyle;
// Svelte passes elements on as they are when it copies state, and this is how it recognises them.
globalThis.EventTarget = Node;
