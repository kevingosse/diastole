// What the page itself remembers: scroll positions, focus, text in fields that no state holds. And whether anything shows.

/** Names an element by its tag and classes, and its number among those that look the same. */
const looks = (e) => `${e.localName}.${[...e.classList].filter((c) => !c.startsWith("svelte-")).sort().join(".")}`;
function place(element) {
  const same = [...document.querySelectorAll(element.localName)].filter((e) => looks(e) === looks(element));
  return [looks(element), same.indexOf(element)];
}
const find = ([look, index]) => [...document.querySelectorAll(look.split(".")[0])].filter((e) => looks(e) === look)[index];

export function saveView() {
  const scroll = [], fields = [];
  for (const e of document.body.querySelectorAll("*")) if (e.scrollTop || e.scrollLeft) scroll.push([place(e), e.scrollTop, e.scrollLeft]);
  for (const e of document.querySelectorAll("input, textarea, select")) fields.push([place(e), e.type === "checkbox" || e.type === "radio" ? e.checked : e.value]);
  const focus = document.activeElement;
  return { scroll, fields, focus: focus && focus !== document.body ? [place(focus), focus.selectionStart ?? null, focus.selectionEnd ?? null] : null };
}

export function restoreView(view) {
  if (!view) return;
  for (const [where, value] of view.fields) {
    const e = find(where);
    if (!e) continue;
    const property = typeof value === "boolean" ? "checked" : "value";
    if (e[property] === value) continue;
    e[property] = value;
    e.dispatchEvent(new Event("input", { bubbles: true }));
    if (e.localName === "select") e.dispatchEvent(new Event("change", { bubbles: true }));
  }
  for (const [where, top, left] of view.scroll) find(where)?.scrollTo({ top, left, behavior: "instant" });
  if (view.focus) {
    const [where, start, end] = view.focus, e = find(where);
    e?.focus({ preventScroll: true });
    if (start != null) try { e?.setSelectionRange(start, end); } catch { /* not a text field any more */ }
  }
}

/** Counts things a user could see: text, pictures, painted boxes. 0 means a blank window. Stops at `enough`. */
export function countMarks(enough = 200) {
  let marks = 0;
  const visit = (element) => {
    const style = getComputedStyle(element);
    if (style.display === "none" || style.opacity === "0") return;
    if (style.visibility === "visible") {
      const box = element.getBoundingClientRect();
      if (box.width >= 1 && box.height >= 1 && box.right > 0 && box.bottom > 0 && box.left < innerWidth && box.top < innerHeight) {
        if (/^(svg|canvas|img|input|textarea|select|progress|meter)$/.test(element.localName)) marks++;
        else if (style.backgroundImage !== "none" || parseFloat(style.borderTopWidth) > 0 || !/^(transparent|rgba\(0, 0, 0, 0\))$/.test(style.backgroundColor)) marks++;
        for (const node of element.childNodes) if (node.nodeType === 3 && node.data.trim()) { marks++; break; }
      }
    }
    for (const child of element.children) if (marks < enough) visit(child);
  };
  for (const child of document.body.children) visit(child);
  return marks;
}
