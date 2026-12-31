// The app as the UI sees it: `import { app } from "host"`.
import contract from "dia:contract";
import { post } from "./bridge.js";

const data = $state({});
const streams = {};
const waiting = new Map();
let calls = 0;

export const app = {};
for (const name of contract.data) Object.defineProperty(app, name, { enumerable: true, get: () => data[name] });
for (const [name, length] of Object.entries(contract.streams)) {
  streams[name] = new Float32Array(length);
  Object.defineProperty(app, name, { enumerable: true, get: () => streams[name] });
}
for (const [name, returns] of Object.entries(contract.commands)) {
  app[name] = (...args) => {
    while (args.length && args.at(-1) === undefined) args.pop();
    // Pointer events and other things that aren't data: onclick={app.next} passes an event nobody meant to send.
    const a = args.filter((arg) => !(typeof arg === "object" && arg !== null && "currentTarget" in arg)).map((arg) => $state.snapshot(arg) ?? null);
    if (!returns) return post({ t: "call", m: name, a });
    const id = ++calls;
    post({ t: "call", m: name, a, id });
    return new Promise((resolve, reject) => waiting.set(id, { resolve, reject }));
  };
}

/** Applies one message from the runtime. */
export function receive(message) {
  switch (message.t) {
    case "set": return write(message.p, message.v);
    case "splice": return void at(message.p)?.splice(message.i, message.n, ...message.v);
    case "batch": return message.m.forEach(receive);
    case "ret": waiting.get(message.id)?.resolve(message.v); return void waiting.delete(message.id);
    case "fail": waiting.get(message.id)?.reject(new Error(message.e)); return void waiting.delete(message.id);
  }
}

export function load(values) {
  for (const name in values) merge(data, name, values[name]);
}

export function useStreams(numbers, places) {
  for (const [name, [offset, length]] of Object.entries(places)) if (name in streams) streams[name] = numbers.subarray(offset, offset + length);
}

/** "tracks[3].liked" is ["tracks", 3, "liked"]. */
const steps = (path) => path.match(/[^.[\]]+/g).map((step) => (/^\d+$/.test(step) ? Number(step) : step));
const at = (path) => steps(path).reduce((value, step) => value?.[step], data);

function write(path, value) {
  const keys = steps(path), last = keys.pop();
  const parent = keys.reduce((object, key) => object?.[key], data);
  if (parent) merge(parent, last, value);
}

/** Changes only what differs, so that an app which sends a whole list again doesn't redraw the whole list. */
function merge(parent, key, next) {
  const old = parent[key];
  if (Array.isArray(old) && Array.isArray(next)) mergeList(old, next);
  else if (isObject(old) && isObject(next)) {
    for (const field in old) if (!(field in next)) delete old[field];
    for (const field in next) merge(old, field, next[field]);
  } else if (old !== next) parent[key] = next;
}

function mergeList(old, next) {
  const byId = isObject(next[0]) && "id" in next[0] ? new Map(old.map((item) => [item?.id, item])) : null;
  for (let i = 0; i < next.length; i++) {
    const same = byId?.get(next[i]?.id);
    if (same && old[i] !== same) old[i] = same;
    if (i < old.length && (same || !byId)) merge(old, i, next[i]);
    else old[i] = next[i];
  }
  if (old.length !== next.length) old.length = next.length;
}

const isObject = (value) => typeof value === "object" && value !== null && !Array.isArray(value);
