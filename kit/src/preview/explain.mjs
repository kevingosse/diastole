// Turns what web/preview.js measured about an element into sentences.

/** @param {object} o the result of __preview.explain @param {{file: string, line: number}[]} rules source of every CSS rule */
export function describe(o, rules) {
  const lines = [], say = (label, text) => lines.push(`${label}: ${text}`);
  const [x, y, w, h] = o.box, p = o.parent;
  lines.push(`${o.what}${o.count > 1 ? `, the first of ${o.count}` : ""}`);
  say("box", `x ${x}, y ${y}, ${w} x ${h}  (display ${o.display}, position ${o.position}${o.margin !== "0px" ? `, margin ${o.margin}` : ""}${o.padding !== "0px" ? `, padding ${o.padding}` : ""})`);
  if (o.size[0] !== undefined && (Math.abs(o.size[0] - w) > 1 || Math.abs(o.size[1] - h) > 1)) say("transform", `laid out as ${o.size[0]} x ${o.size[1]}, then transformed`);

  if (o.position === "absolute" || o.position === "fixed") say("placed by", `inset, top and left (${o.position})`);
  else if (p.display.includes("flex")) say("placed by", `${p.what}, a flex ${p.direction} with ${p.children} children, ${p.box[0]} x ${p.box[1]}, gap ${p.gap}, justify-content ${p.justify}, align-items ${p.align}. This item: flex ${o.flex}${o.alignSelf !== "auto" ? `, align-self ${o.alignSelf}` : ""}`);
  else if (p.display.includes("grid")) say("placed by", `${p.what}, a grid. Columns: ${short(p.columns)}. Rows: ${short(p.rows)}. Gap ${p.gap}`);
  else say("placed by", `${p.what}, a ${p.display}, ${p.box[0]} x ${p.box[1]}`);

  const [contentW, clientW, contentH, clientH] = o.scroll;
  if (contentW > clientW + 1 || contentH > clientH + 1) say("overflow", `the content needs ${contentW} x ${contentH}, the box has ${clientW} x ${clientH} (overflow ${o.overflow})`);
  if (!o.visible) say("NOT VISIBLE", "display, visibility or opacity hides it");
  if (o.clippers.length) say("cut off by", o.clippers.join(", "));
  if (o.through) say("clicks", "go through it (pointer-events: none)");
  if (o.covered) say("covered by", `${o.covered}, at its centre`);
  if (o.opacity.length) say("opacity", o.opacity.join(" x "));
  if (o.stacking.length) say("stacking, inner to outer", o.stacking.join(" < "));
  if (o.animations.length) say("animating", o.animations.join("; "));

  const source = (from) => {
    if (from.inline) return "style attribute";
    const at = o.ruleCount === rules.length ? rules[from.rule] : null;
    return `${from.selector}${from.context.length ? ` in ${from.context.join(" ")}` : ""}${at?.line ? `  ${at.file}:${at.line}` : ""}`;
  };
  lines.push("styles:");
  for (const { name, value, computed, from, beaten } of o.declarations) {
    const result = computed && computed !== value && /var\(|calc|%|em\b|[vf]r?\b|min|max|clamp|auto|v[wh]/.test(value) && !/^(animation|transition|background|mask|border-image)/.test(name) ? ` = ${short(computed)}` : "";
    lines.push(`  ${name}: ${short(value)}${result}   <- ${source(from)}${beaten.length ? `   (wins over ${beaten.map((b) => `${short(b.value)} from ${source(b.from)}`).join("; ")})` : ""}`);
  }
  if (!o.declarations.length) lines.push("  none: no rule matches this element");
  return lines.join("\n");
}

const short = (text) => (text.length > 110 ? `${text.slice(0, 107)}...` : text);
