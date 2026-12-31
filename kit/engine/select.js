// <select>. The engine knows neither options nor lists: it gets the chosen label, and all labels because the widest one sets
// the width. The list that opens is made of ordinary nodes at the end of the window. It looks and behaves like Chromium's.
import { effect, render_effect } from "svelte/internal/client";
import { is } from "../node_modules/svelte/src/internal/client/proxy.js";
import { guarded, now } from "./clock.js";
import { dispatch, listenersChanged, submit, windowSize } from "./events.js";
import { computedStyle, measure } from "./measure.js";
import { Node, giveBack, hide, insert, newId, root, setAttribute, show, unlink } from "./tree.js";

const native = globalThis.__dia;
/** Selects whose options changed. They're brought up to date when somebody looks, or when the script is done. */
const stale = new Set();
let open = null;

class Select {
  /** The chosen option's node. */
  chosen = null;
  /** The value that the UI gave it, in an array. Whenever the options change, it decides again. */
  wish = null;
  /** The user or the UI has chosen: `selected` attributes don't count any more. */
  decided = false;
  set = null;
  options = [];
  /** Engine ids of the two inner blocks and their texts, and what they show. */
  parts = null;
  label = null;
  labels = null;
}
const stateOf = (node) => (node.choice ??= new Select());

function* items(parent, group = null) {
  for (let n = parent.first; n; n = n.next) {
    if (n.name === "option") yield { node: n, group };
    else if (n.name === "optgroup" && !group) { yield { node: n, group: null, isGroup: true }; yield* items(n, n); }
  }
}
const textIn = (node) => { let text = ""; for (let n = node.first; n; n = n.next) text += n.type === "text" ? n.data : textIn(n); return text; };
const labelOf = (node) => node.attributes?.label || (node.name === "optgroup" ? "" : textOf(node));
const textOf = (option) => textIn(option).replace(/[ \t\n\f\r]+/g, " ").trim();
const cantBeUsed = (node) => node.attributes?.disabled !== undefined;
const legendOf = (fieldset) => { let n = fieldset.first; while (n && n.name !== "legend") n = n.next; return n; };
/** Whether a control can't be used, because of itself or of a fieldset around it. What is in the fieldset's legend can. */
export function isOff(node) {
  if (cantBeUsed(node)) return true;
  for (let at = node; at.parent; at = at.parent) if (at.parent.name === "fieldset" && cantBeUsed(at.parent) && at !== legendOf(at.parent)) return true;
  return false;
}
const canChoose = (option) => !cantBeUsed(option) && !(option.parent?.name === "optgroup" && cantBeUsed(option.parent));

/** `option.value` as text, and as the UI wrote it. */
export const optionText = (option) => option.attributes?.value ?? textOf(option);
const valueOf = (option) => (option.raw ? option.raw[0] : optionText(option));

// ---------------------------------------------------------------- choosing

/** Something in an option, a group or the list of them changed. `list`: which options there are, or their values. */
export function changed(node, list) {
  while (node && node.name !== "select") node = /^(option|optgroup)$/.test(node.name) || node.type !== "element" ? node.parent : null;
  if (!node) return;
  const s = stateOf(node);
  s.listChanged ||= list;
  if (!node.id) return;
  if (!stale.size) queueMicrotask(settle);
  stale.add(node);
}
/** An option got or lost its `selected` attribute. */
export function preselected(option, on) {
  let node = option.parent;
  if (node?.name === "optgroup") node = node.parent;
  if (node?.name !== "select") return;
  const s = stateOf(node);
  if (s.decided || s.wish) return;
  if (on) s.chosen = option; else if (s.chosen === option) s.chosen = null;
  changed(node, true);
}

export function settle() {
  if (!stale.size) return;
  const list = [...stale];
  stale.clear();
  for (const node of list) if (node.id) update(node);
}

function update(node) {
  const s = stateOf(node);
  s.options = [];
  for (const item of items(node)) if (!item.isGroup) s.options.push(item.node);
  if (s.listChanged) {
    s.listChanged = false;
    if (s.wish) s.chosen = s.options.find((o) => is(valueOf(o), s.wish[0])) ?? null;
    else {
      if (!s.decided) s.chosen = s.options.findLast((o) => o.attributes?.selected !== undefined) ?? s.chosen;
      if (!s.options.includes(s.chosen)) s.chosen = s.options.find(canChoose) ?? null;
    }
  }
  if (!node.id) return;
  write(node, s);
  if (open?.node === node) refill();
}

const WIDTHS = "display: block; text-indent: 0; height: 0; overflow: hidden; visibility: hidden; white-space: pre", LABEL = "display: block; text-indent: 0; overflow: hidden; text-overflow: inherit; white-space: pre; pointer-events: none";

/** Tells the engine what the closed box shows. */
function write(node, s) {
  const labels = s.options.map((o) => (o.parent === node ? "" : "    ") + labelOf(o)).join("\n");
  // Something invisible keeps the height of a line.
  const label = (s.chosen && labelOf(s.chosen)) || "​";
  if (!s.parts) {
    s.parts = [newId(), newId(), newId(), newId()];
    const [widths, text, shown, chosen] = s.parts;
    native.element(widths, node.id, 0, "dia-widths");
    native.set(widths, "style", WIDTHS);
    native.text(text, widths, 0, labels);
    native.element(shown, node.id, 0, "dia-label");
    native.set(shown, "style", LABEL);
    native.text(chosen, shown, 0, label);
  } else {
    if (s.labels !== labels) native.data(s.parts[1], labels);
    if (s.label !== label) native.data(s.parts[3], label);
  }
  s.labels = labels;
  s.label = label;
}

/** The engine knows the select now, or doesn't any more. */
export function shown(node) {
  listenersChanged("pointerdown", 1);
  listenersChanged("keydown", 1);
  stateOf(node).listChanged = true;
  update(node);
}
export function hidden(node) {
  if (open?.node === node) close();
  listenersChanged("pointerdown", -1);
  listenersChanged("keydown", -1);
  const s = stateOf(node);
  if (s.parts) for (const id of s.parts) giveBack(id);
  s.parts = null;
}

/** `value={get()}`, with `bind:` also `set`. Same rules as Svelte's own bind_select_value(). */
export function bindSelect(node, get, set) {
  const s = stateOf(node);
  let mounting = true;
  s.set = set;
  // After the options that `{#each}` makes.
  effect(() => {
    const value = get();
    if (!mounting || value !== undefined || !set) wish(node, value);
    else {
      stateOf(node).listChanged = true;
      update(node);
      if (s.chosen) { const own = valueOf(s.chosen); set(own); s.wish = [own]; }
    }
    mounting = false;
  });
}
/** `value={get()}` of an option. */
export function bindOption(node, get) {
  render_effect(() => {
    const value = get();
    if (node.raw && is(node.raw[0], value)) return;
    node.raw = [value];
    setAttribute(node, "value", value ?? "");
    changed(node, true);
  });
}
export function wish(node, value) {
  const s = stateOf(node);
  s.wish = [value];
  s.decided = true;
  changed(node, true);
}

const fresh = (node) => { const s = stateOf(node); if (stale.delete(node) || !node.id) { s.listChanged ||= !node.id; update(node); } return s; };
/** What `bind:this` and events show: `select.value` and `select.selectedIndex`. */
export const selectValue = (node) => { const { chosen } = fresh(node); return chosen ? optionText(chosen) : ""; };
export const selectIndex = (node) => { const { options, chosen } = fresh(node); return options.indexOf(chosen); };
export function chooseIndex(node, index) { put(node, fresh(node).options[index] ?? null); }
export function chooseValue(node, text) { put(node, withText(node, text)); }
const withText = (node, text) => fresh(node).options.find((o) => optionText(o) === String(text)) ?? null;
/** What the user had chosen before the UI was swapped. */
export function restoreChoice(node, text) { choose(node, withText(node, text)); }

function put(node, option) {
  const s = stateOf(node);
  s.chosen = option;
  s.decided = true;
  if (node.id) write(node, s);
}
/** The user chose this one. */
export function choose(node, option) {
  const s = stateOf(node);
  if (!option || option === s.chosen) return;
  put(node, option);
  dispatch(node, "input", { data: null, inputType: "" });
  if (s.set) { const value = valueOf(option); s.wish = [value]; guarded(() => s.set(value)); }
  dispatch(node, "change");
}

// ---------------------------------------------------------------- keys

const LETTERS_WITHIN = 1000;
let typed = "", typedAt = 0;

/** The next option that can be chosen, `by` steps further. */
function step(options, from, by) {
  const way = Math.sign(by);
  let at = from, last = from;
  for (let left = Math.abs(by); left; ) {
    at += way;
    if (at < 0 || at >= options.length) break;
    if (canChoose(options[at])) { last = at; left--; }
  }
  return options[last] ?? null;
}
/** Where a key leads. undefined: it isn't about moving. */
function moved(options, from, k) {
  switch (k.key) {
    case "ArrowDown": case "ArrowRight": return step(options, from, 1);
    case "ArrowUp": case "ArrowLeft": return from < 0 ? step(options, options.length, -1) : step(options, from, -1);
    case "PageDown": return step(options, from, open ? open.page : 3);
    case "PageUp": return step(options, from, open ? -open.page : -3);
    case "Home": return step(options, -1, 1);
    case "End": return step(options, options.length, -1);
  }
  if (k.key.length !== 1 || (k.key === " " && !typing())) return undefined;
  // Typing a label chooses it. The same letter again goes on to the next one.
  typed = (typing() ? typed : "") + k.key.toLowerCase();
  typedAt = now();
  const same = [...typed].every((c) => c === typed[0]), text = same ? typed[0] : typed;
  const first = same ? from + 1 : Math.max(from, 0);
  for (let i = 0; i < options.length; i++) {
    const option = options[(first + i) % options.length];
    if (canChoose(option) && labelOf(option).toLowerCase().startsWith(text)) return option;
  }
  return null;
}
const typing = () => typed !== "" && now() - typedAt < LETTERS_WITHIN;

/** A key on the closed box, after the UI's own listeners. @returns whether it was used */
export function closedKey(node, k) {
  if (isOff(node) || k.mods & (CTRL | META)) return false;
  const opens = k.key === "F4" || (k.key === " " && !typing()) || (k.mods & ALT && /^Arrow(Up|Down)$/.test(k.key));
  if (opens) { if (!k.repeat) openList(node); return true; }
  if (k.mods & ALT) return false;
  if (k.key === "Enter") { submit(node.id); return true; }
  const { options, chosen } = fresh(node), to = moved(options, options.indexOf(chosen), k);
  if (to === undefined) return false;
  choose(node, to);
  return true;
}
const CTRL = 1, ALT = 4, META = 8;

/** While the list is open, all keys go there. @returns whether the usual may happen */
export function openKey(kind, k) {
  if (kind === "up") return false;
  const { node, options, lit } = open;
  if (k.key === "Escape" || k.key === "F4" || (k.mods & ALT && /^Arrow(Up|Down)$/.test(k.key))) { close(); return false; }
  if (k.key === "Enter" || k.key === "Tab" || (k.key === " " && !typing())) {
    close();
    choose(node, lit);
    return k.key === "Tab";
  }
  if (k.mods & (CTRL | ALT | META)) return false;
  const to = moved(options, options.indexOf(lit), k);
  if (to) { light(to); open.rows.get(to)?.scrollIntoView({ block: "nearest", behavior: "instant" }); }
  return false;
}

// ---------------------------------------------------------------- the open list

/** To follow the pointer, and to close when something else is scrolled or gets the focus. */
const WHILE_OPEN = ["pointermove", "pointerup", "wheel", "focus"];
export const isOpen = () => open !== null;
export const isOpenFor = (node) => open !== null && open.node === node;
export const inList = (node) => open !== null && node !== null && open.box.contains(node);

/** The pointer pressed on a select. */
export function pressed(node, closed) {
  if (closed !== node && !isOff(node)) openList(node);
}
/** The pointer did something in the list. */
export function listPointer(kind, node, p) {
  while (node !== open.box && !node.option) node = node.parent;
  const option = node.option && canChoose(node.option) ? node.option : null;
  if (kind === "move" && option) light(option);
  else if (kind === "up" && p.button === 0 && option) { const { node: select } = open; close(); choose(select, option); }
}

/** Closes the list without choosing. @returns whose it was */
export function close() {
  if (!open) return null;
  const { node, box } = open;
  open = null;
  typed = "";
  for (const type of WHILE_OPEN) listenersChanged(type, -1);
  unlink(box);
  hide(box);
  return node;
}

function openList(node) {
  close();
  const s = fresh(node);
  if (!node.id) return;
  const box = new Node("element", "dia-popup", null);
  open = { node, box, options: s.options, lit: s.chosen, rows: new Map(), looks: new Map(), page: 1 };
  for (const type of WHILE_OPEN) listenersChanged(type, 1);
  typed = "";
  fill();
  setAttribute(box, "style", `${BOX}; visibility: hidden; left: 0; top: 0`);
  insert(root, box, null);
  place();
}

/** The options changed while the list is open. */
function refill() {
  const { box, options, lit } = open, s = stateOf(open.node), top = box.scrollTop;
  const at = options.indexOf(lit);
  open.options = s.options;
  open.lit = s.options.includes(lit) ? lit : s.options[at] ?? s.chosen;
  while (box.first) { const { first } = box; unlink(first); hide(first); }
  open.rows.clear();
  fill();
  place();
  box.scrollTo({ top, behavior: "instant" });
}

const ROW = "display: block; min-height: 1.2em; padding: 0 2px 1px; white-space: pre; line-height: normal; overflow: visible";
const BOX = "display: block; position: fixed; z-index: 2147483647; margin: 0; padding: 0; box-sizing: border-box; overflow: hidden auto; overscroll-behavior: contain; border-radius: 0; cursor: default; box-shadow: 0 3px 10px rgb(0 0 0 / .25)";

/** Rows with the styles that the options have where the UI wrote them. */
function fill() {
  // For a moment the engine gets the options themselves, so that it can say what they look like.
  const { node, box } = open, { chosen } = stateOf(node), twins = new Node("element", "dia-options", null);
  setAttribute(twins, "style", "display: block; position: absolute; width: 0; height: 0; overflow: hidden; visibility: hidden; outline: 0 solid light-dark(#000, #fff)");
  show(twins, node.id, 0);
  for (let n = node.first; n; n = n.next) show(n, twins.id, 0);
  if (chosen?.id) native.set(chosen.id, "checked", "");
  const style = computedStyle(node), dark = !/^rgb\(0/.test(computedStyle(twins).outlineColor);
  const bare = style.appearance === "none", start = (parseFloat(style.paddingLeft) || 0) + (bare ? 0 : 4);
  const paper = opaque(style.backgroundColor, style.color, dark);
  open.base = `${fontOf(style)}; color: ${style.color}; background-color: ${paper.color}; background-image: ${paper.image}; text-align: ${style.textAlign}; border: 1px solid ${dark ? "#858585" : "#767676"}; color-scheme: ${dark ? "dark" : "light"}`;
  open.light = dark ? "background-color: rgb(153, 200, 255); color: rgb(59, 59, 59)" : "background-color: rgb(25, 103, 210); color: white";
  for (const { node: item, group, isGroup } of items(node)) {
    const own = item.id ? computedStyle(item) : null;
    if (!own || own.display === "none") continue;
    const row = new Node("element", isGroup ? "dia-group" : "dia-row", null);
    row.option = isGroup ? null : item;
    const off = cantBeUsed(item) || (group && cantBeUsed(group));
    const color = off ? (dark ? "#aaa" : "gray") : own.color, inset = isGroup ? start + 2 : group ? start + 20 : start;
    open.looks.set(row, `${ROW}; ${fontOf(own)}; color: ${color}; background-color: ${own.backgroundColor}; padding-left: ${inset}px`);
    insert(row, new Node("text", "", labelOf(item) || "​"), null);
    if (!isGroup) open.rows.set(item, row);
    setAttribute(row, "style", lookOf(row));
    insert(box, row, null);
  }
  for (let n = node.first; n; n = n.next) hide(n);
  hide(twins);
}
const fontOf = (s) => `font: ${s.fontStyle} ${s.fontWeight} ${s.fontSize} ${s.fontFamily}; letter-spacing: normal; text-transform: ${s.textTransform}`;
const lookOf = (row) => (row.option && row.option === open.lit ? `${open.looks.get(row)}; ${open.light}` : open.looks.get(row));

/** Chromium lays a translucent background on white, which makes light text unreadable. Here the paper suits the text. */
function opaque(background, text, dark) {
  const channels = (color) => (/^rgba?\(/.test(color) ? color.match(/[\d.]+/g).map(Number) : null), b = channels(background), t = channels(text);
  if (!b || b.length < 4 || b[3] === 1) return { color: background, image: "none" };
  const light = t ? (t[0] * 299 + t[1] * 587 + t[2] * 114) / 255000 : dark ? 1 : 0;
  return { color: light > 0.5 ? "#1e1e1e" : "#fff", image: `linear-gradient(${background}, ${background})` };
}

/** Below the box if it fits there, else where there's more room. Never beyond the window. */
function place() {
  const { box, node } = open, rect = measure(node).rect, { innerWidth, innerHeight } = windowSize;
  setAttribute(box, "style", `${BOX}; ${open.base}; visibility: hidden; left: 0; top: 0; width: max-content; min-width: ${rect.width}px; max-width: ${innerWidth}px`);
  const { width, height } = measure(box).rect, row = [...open.rows.values()].reduce((most, r) => Math.max(most, measure(r).rect.height), 1);
  const most = Math.min(height, 20 * row + 2), below = innerHeight - rect.bottom, above = rect.top;
  const down = most <= below || below >= above, tall = Math.ceil(Math.min(most, down ? below : above)), wide = Math.min(innerWidth, Math.ceil(width) + (tall < height ? 10 : 0));
  const left = Math.max(0, Math.min(rect.left, innerWidth - wide)), top = down ? rect.bottom : rect.top - tall;
  open.page = Math.max(1, Math.floor((tall - 2) / row) - 1);
  setAttribute(box, "style", `${BOX}; ${open.base}; left: ${left}px; top: ${top}px; width: ${wide}px; height: ${tall}px`);
  open.rows.get(open.lit)?.scrollIntoView({ block: "nearest", behavior: "instant" });
}

function light(option) {
  const before = open.rows.get(open.lit), after = open.rows.get(option);
  if (before === after) return;
  open.lit = option;
  for (const row of [before, after]) if (row) setAttribute(row, "style", lookOf(row));
}
