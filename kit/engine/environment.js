// What a plain JavaScript engine lacks and Svelte or a UI expects. Loaded first.
import "./clock.js";
import { log } from "../web/bridge.js";

const native = globalThis.__dia;
const dummy = () => {};

globalThis.console = Object.fromEntries(["log", "info", "warn", "error", "debug"].map((level) => [level, (...parts) => log(level === "error" || level === "warn" ? level : "info", ...parts)]));
globalThis.queueMicrotask ??= (run) => { Promise.resolve().then(run); };
globalThis.structuredClone ??= (value) => copy(value, new Map());
globalThis.customElements ??= { get: dummy, define: dummy };
globalThis.URLSearchParams ??= class {};
globalThis.URL ??= class {};
globalThis.AbortController ??= class {
  signal = { aborted: false, reason: undefined, listeners: [], addEventListener(_, run) { this.listeners.push(run); }, removeEventListener: dummy };
  abort(reason) {
    if (this.signal.aborted) return;
    Object.assign(this.signal, { aborted: true, reason });
    for (const run of this.signal.listeners) run();
  }
};
/** Only the two questions Svelte and "ui" ask. The answers arrive again when the system's settings change. */
const media = [];
globalThis.matchMedia = (query) => {
  const ask = () => { const { reducedMotion, dark } = native.media(); return /reduced-motion/.test(query) ? reducedMotion : /dark/.test(query) ? dark : /light/.test(query) ? !dark : false; };
  const list = { media: query, matches: ask(), listeners: [], addEventListener(_, run) { this.listeners.push(run); }, removeEventListener(_, run) { this.listeners = this.listeners.filter((l) => l !== run); }, ask };
  media.push(list);
  return list;
};
export function mediaChanged() {
  for (const list of media) {
    const matches = list.ask();
    if (matches === list.matches) continue;
    list.matches = matches;
    for (const run of list.listeners) run({ matches });
  }
}

function copy(value, seen) {
  if (typeof value !== "object" || value === null) return value;
  if (seen.has(value)) return seen.get(value);
  if (value instanceof Date) return new Date(value.getTime());
  const result = Array.isArray(value) ? [] : value instanceof Map ? new Map() : value instanceof Set ? new Set() : {};
  seen.set(value, result);
  if (value instanceof Map) for (const [k, v] of value) result.set(copy(k, seen), copy(v, seen));
  else if (value instanceof Set) for (const v of value) result.add(copy(v, seen));
  else for (const key in value) result[key] = copy(value[key], seen);
  return result;
}

// QuickJS has no Intl. Numbers and dates get the user's own separators and order from the system.
const { decimal, group } = native.locale();
export function formatNumber(value, { decimals, compact, percent } = {}) {
  if (!Number.isFinite(value)) return String(value);
  let number = percent ? value * 100 : value, unit = percent ? "%" : "";
  if (compact) for (const [size, name] of [[1e12, "T"], [1e9, "B"], [1e6, "M"], [1e3, "K"]]) if (Math.abs(number) >= size) { number /= size; unit = name; break; }
  const digits = decimals ?? (compact ? (Math.abs(number) < 100 ? 1 : 0) : percent ? 0 : 3);
  const [whole, fraction = ""] = Math.abs(number).toFixed(digits).split(".");
  const kept = decimals === undefined ? fraction.replace(/0+$/, "") : fraction;
  return `${number < 0 ? "-" : ""}${whole.replace(/\B(?=(\d{3})+$)/g, group)}${kept && decimal + kept}${unit}`;
}
Number.prototype.toLocaleString = function (_, options = {}) {
  const { minimumFractionDigits: min, maximumFractionDigits: max } = options;
  let text = formatNumber(this.valueOf(), { decimals: max ?? min, percent: options.style === "percent", compact: options.notation === "compact" });
  if (max !== undefined && min !== max && text.includes(decimal)) text = text.replace(new RegExp(`\\${decimal}?0{1,${max - (min ?? 0)}}$`), "");
  return text;
};
globalThis.Intl ??= {
  NumberFormat: class { constructor(_, options) { this.options = options; } format(value) { return Number(value).toLocaleString(undefined, this.options); } },
  DateTimeFormat: class { constructor(_, options) { this.options = options; } format(date) { return native.formatDate(Number(date ?? Date.now()), JSON.stringify(this.options ?? {})); } },
};
for (const [name, defaults] of [["toLocaleDateString", { dateStyle: "short" }], ["toLocaleTimeString", { timeStyle: "medium" }], ["toLocaleString", { dateStyle: "short", timeStyle: "medium" }]]) {
  Date.prototype[name] = function (_, options) { return native.formatDate(this.getTime(), JSON.stringify(options ?? defaults)); };
}
String.prototype.localeCompare = function (other) { return native.compare(String(this), String(other)); };
