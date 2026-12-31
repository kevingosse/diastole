// Carries `$state` from one UI to the next. The compiler (src/compile/keep.mjs) adds the calls.
//
// Values are filed under the component's place in the tree, "App/Sidebar/Row#2", and the variable's name. A component
// that moved or a variable that was renamed starts fresh; everything else continues.
import { getContext, onDestroy, setContext } from "svelte";

const PARENT = Symbol();
const root = { name: "", children: new Set(), counts: {}, path: "" };
const modules = new Map();
let saved = {};
export const report = { kept: 0, reset: [] };

export function restore(state) {
  saved = state?.values ?? {};
}

export function keepComponent(name) {
  const parent = getContext(PARENT) ?? root;
  const base = `${parent.path}/${name.replace(/\.svelte$/, "")}`;
  const index = (parent.counts[base] = (parent.counts[base] ?? -1) + 1);
  const me = { name, children: new Set(), counts: {}, path: index ? `${base}#${index}` : base, readers: null };
  parent.children.add(me);
  setContext(PARENT, me);
  onDestroy(() => parent.children.delete(me));
  return keeper(me);
}

export function keepModule(name) {
  const me = { path: `module/${name}`, readers: null };
  modules.set(name, me);
  return keeper(me);
}

function keeper(me) {
  return {
    value(name, initial) {
      const first = initial(), values = saved[me.path];
      if (!values || !Object.hasOwn(values, name)) return first;
      const old = decode(values[name]);
      delete values[name]; // a component created later at the same place is a new one
      if (fits(old, first)) { report.kept++; return old; }
      report.reset.push(`${me.path.replace(/^\//, "")}: ${name}`);
      return first;
    },
    track(readers) { me.readers = readers; },
  };
}

/** Reads every live value, as plain JSON. */
export function snapshot() {
  const values = {};
  const read = (me, path) => {
    if (!me.readers) return;
    for (const [name, reader] of Object.entries(me.readers)) {
      const value = encode(reader());
      if (value !== undefined) (values[path] ??= {})[name] = value;
    }
  };
  const visit = (node, path) => {
    const counts = {};
    // Numbered by what is alive now, the way a fresh UI will count them.
    for (const child of node.children) {
      const base = `${path}/${child.name.replace(/\.svelte$/, "")}`, index = (counts[base] = (counts[base] ?? -1) + 1);
      const place = index ? `${base}#${index}` : base;
      read(child, place);
      visit(child, place);
    }
  };
  visit(root, "");
  for (const me of modules.values()) read(me, me.path);
  return { values };
}

/** An old value is only used where the new code expects the same kind of thing. */
function fits(old, first) {
  if (first === undefined || first === null || old === null) return true;
  if (Array.isArray(first) || Array.isArray(old)) return Array.isArray(first) && Array.isArray(old);
  if (typeof first !== typeof old) return false;
  if (typeof first !== "object") return true;
  if (Object.getPrototypeOf(first) !== Object.getPrototypeOf(old)) return false;
  return Object.keys(first).every((key) => key in old);
}

// JSON plus the common things it can't say. Functions, elements and class instances aren't kept.
function encode(value, depth = 0) {
  if (value === undefined) return { $: "undefined" };
  if (typeof value === "number" && !Number.isFinite(value)) return { $: "number", v: String(value) };
  if (value === null || typeof value === "string" || typeof value === "number" || typeof value === "boolean") return value;
  if (typeof value !== "object" || depth > 20) return undefined;
  if (value instanceof Date) return { $: "Date", v: value.getTime() };
  if (value instanceof Map) return { $: "Map", v: [...value].map((pair) => encode(pair, depth + 1)) };
  if (value instanceof Set) return { $: "Set", v: [...value].map((item) => encode(item, depth + 1)) };
  if (Array.isArray(value)) return value.map((item) => encode(item, depth + 1) ?? null);
  if (Object.getPrototypeOf(value) !== Object.prototype) return undefined;
  const result = {};
  for (const key in value) {
    const item = encode(value[key], depth + 1);
    if (item !== undefined) result[key === "$" ? "$$" : key] = item;
  }
  return result;
}

function decode(value) {
  if (typeof value !== "object" || value === null) return value;
  if (Array.isArray(value)) return value.map(decode);
  switch (value.$) {
    case "undefined": return undefined;
    case "number": return Number(value.v);
    case "Date": return new Date(value.v);
    case "Map": return new Map(value.v.map(decode));
    case "Set": return new Set(value.v.map(decode));
  }
  return Object.fromEntries(Object.entries(value).map(([key, item]) => [key === "$$" ? "$" : key, decode(item)]));
}
