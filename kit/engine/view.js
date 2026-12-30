// What the page itself remembers: scroll positions, focus, text in fields that no state holds. Same shape as web/view.js,
// so that state can move between a web view and the engine.
import { edited } from "./events.js";
import { restoreChoice } from "./select.js";
import { nodes, root } from "./tree.js";

const native = globalThis.__dia;
const looks = (n) => `${n.name}.${(n.attributes?.class ?? "").split(/\s+/).filter((c) => c && !c.startsWith("svelte-")).sort().join(".")}`;

function* elements(node = root) {
  for (let child = node.first; child; child = child.next) if (child.type === "element") { yield child; yield* elements(child); }
}
function place(node) {
  let index = 0;
  for (const other of elements()) { if (other === node) break; if (looks(other) === looks(node)) index++; }
  return [looks(node), index];
}
function find([look, index]) {
  for (const node of elements()) if (looks(node) === look && index-- === 0) return node;
}

export function saveView() {
  const { scrolled, focused } = native.view(), scroll = [], fields = [];
  for (const [id, top, left] of scrolled) if (nodes[id]) scroll.push([place(nodes[id]), top, left]);
  for (const node of elements()) if (/^(input|textarea|select)$/.test(node.name)) fields.push([place(node), /^(checkbox|radio)$/.test(node.attributes?.type) ? node.checked : node.value]);
  const focus = nodes[focused];
  return { scroll, fields, focus: focus ? [place(focus), focus.selectionStart, focus.selectionEnd] : null };
}

export function restoreView(view) {
  if (!view) return;
  for (const [where, value] of view.fields) {
    const node = find(where);
    if (!node) continue;
    const old = typeof value === "boolean" ? node.checked : node.value;
    if (old === value) continue;
    if (node.name === "select") { restoreChoice(node, value); continue; }
    if (typeof value === "boolean") node.checked = value; else node.value = value;
    edited(node.id, typeof value === "boolean" ? { value: node.value, checked: value } : { value, checked: false });
  }
  for (const [where, top, left] of view.scroll) find(where)?.scrollTo({ top, left });
  if (view.focus) {
    const [where, start, end] = view.focus, node = find(where);
    node?.focus({ preventScroll: true });
    if (start != null) node?.setSelectionRange(start, end);
  }
}
