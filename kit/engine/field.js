// `bind:value` of <input> and <textarea>, by the same rules as Svelte's own bind_value().
import { flushSync, untrack } from "svelte";
import { render_effect } from "svelte/internal/client";

/** What a browser says is in a field: only numbers in those for numbers, and in a slider always one that it can stand on. */
export function clean(node, text) {
  const { type, min, max, step } = node.attributes ?? {};
  if (type === "number") return /^[-+]?(\d+(\.\d*)?|\.\d+)(e[-+]?\d+)?$/i.test(text) && Number.isFinite(Number(text)) ? text.replace(/^\+|\.$/g, "") : "";
  if (type !== "range") return text;
  const low = number(min, 0), high = Math.max(number(max, 100), low), by = step === "any" ? 0 : number(step, 1) || 1;
  const at = Math.min(Math.max(number(text, (low + high) / 2), low), high);
  return String(by ? round(low + Math.min(Math.floor((at - low) / by + 0.5), Math.floor((high - low) / by + 1e-6)) * by) : at);
}
const number = (text, otherwise) => { const n = parseFloat(text); return Number.isFinite(n) ? n : otherwise; };
const round = (n) => Number(n.toFixed(6)); // 0.3, not 0.30000000000000004

export function bindValue(node, get, set) {
  const isNumber = /^(number|range)$/.test(node.attributes?.type), read = () => (isNumber ? (node.value === "" ? null : Number(node.value)) : node.value);
  let typed = false;
  (node.bound ??= {}).value = () => {
    const told = read();
    set(told);
    typed = true;
    // Listeners of the same event find everything done, like in a browser.
    try { flushSync(); } finally { typed = false; }
    const value = get();
    if (value === told) return;
    // The UI wants something else in it. The caret stays, unless it was at the end and there's more now.
    const { selectionStart: start, selectionEnd: end } = node, { length } = node.value;
    node.value = value ?? "";
    if (end === null) return;
    const now = node.value.length, atEnd = start === end && end === length && now > length;
    node.setSelectionRange(atEnd ? now : start, atEnd ? now : Math.min(end, now));
  };
  if (untrack(get) == null && node.value) set(read());
  render_effect(() => {
    const value = get();
    // "1." is 1, and it's too early to write that into the field.
    if (!typed && value !== read()) node.value = value ?? "";
  });
}
