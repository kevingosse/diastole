// What one of the browsers only knows by another name.
import { HOLE, strings, texts } from "../inline.mjs";

/**
 * WebKit has no `app-region` at all, but a custom property isn't forgotten, and the runtime looks for that one there.
 * @param {string} css a stylesheet, or what stands in a style attribute: then `inline` is true
 */
export const forBrowsers = (css, inline = false) => css
  .replace(/-webkit-(?=backdrop-filter\s*:)/g, "")
  .replace(/(^|[{;"'`\s])user-select(\s*:\s*[^;}"'`]+)/g, "$1-webkit-user-select$2;user-select$2")
  .replace(/(^|[{;"'`\s])((?:-webkit-)?app-region)(\s*:\s*[^;}"'`]+)/g, "$1$2$3;--app-region$3")
  .replace(/(^|[{;"'`\s])text-decoration\s*:\s*([^;}"'`]+)/g, (all, before, value) => before + (textDecoration(value, inline) ?? all.slice(before.length)))
  .replace(/\bcolor-mix\((?!\s*(?:in\s|var\(|\uFDD0))\s*/g, "color-mix(in oklab, ");

const LINE = /^(none|underline|overline|line-through)$/i, STYLE = /^(solid|double|dotted|dashed|wavy)$/i, THICKNESS = /^(auto|from-font|[\d.+-].*|(calc|min|max|clamp)\(.*|\uFDD0\d+\uFDD0(px|r?em|%))$/i;
const wordsOf = (value) => value.match(/(?:[^\s(]|\((?:[^()]|\((?:[^()]|\([^()]*\))*\))*\))+/g) ?? [];
/** Words that could be anything until the UI runs. */
const isOpen = (word) => /^(var\(|\uFDD0)/.test(word) && !THICKNESS.test(word);

/** Whether a `text-decoration` can't be put into words that WebKit knew before Safari 26. */
export const tooOpenForWebKit = (value) => { const words = wordsOf(value.replace(/!\s*important\s*$/, "")); return words.length > 1 && words.filter((word) => /^var\(/.test(word)).length > 1; };

/** `text-decoration` in its long names: before Safari 26, WebKit takes only the line in the short one. */
function textDecoration(text, inline) {
  const [, value, important] = text.match(/^(.*?)\s*(!\s*important)?\s*$/s), words = wordsOf(value), open = words.filter(isOpen);
  if (words.every((word) => /^(none|underline|overline|line-through|inherit|initial|unset|revert|revert-layer)$/i.test(word)) || (words.length === 1 && open[0]?.startsWith("var("))) return;
  const take = (pattern) => words.filter((word) => pattern.test(word)), rest = words.filter((word) => !open.includes(word) && ![LINE, STYLE, THICKNESS].some((pattern) => pattern.test(word)));
  const known = { line: take(LINE).join(" "), style: take(STYLE)[0], color: rest[0], thickness: take(THICKNESS)[0] };
  const declare = (parts) => Object.entries(parts).map(([name, part]) => `${name}: ${part}${important ? " !important" : ""}`).join("; ");
  const long = ({ line, style, color, thickness }) => declare({ "text-decoration-line": line, "text-decoration-style": style, "text-decoration-color": color, "text-decoration-thickness": thickness });
  if (!open.length) return long({ line: known.line || "none", style: known.style ?? "solid", color: known.color ?? "currentcolor", thickness: known.thickness ?? "auto" });
  // The old short name takes everything but a thickness, and drops a text that it doesn't understand.
  if (open.every((word) => word.startsWith(HOLE))) return declare({ "-webkit-text-decoration": words.filter((word) => !THICKNESS.test(word)).join(" "), "text-decoration-thickness": known.thickness ?? "auto", "text-decoration": value });
  if (open.length > 1) return;
  // A variable is only looked at later. Whatever it holds, the other names don't understand it and start from their initial value.
  const guess = long({ line: known.line || open[0], style: known.style ?? open[0], color: known.color ?? open[0], thickness: known.thickness ?? open[0] });
  return inline ? guess : `${declare({ "text-decoration": value })}; @supports not (text-decoration: underline red) { ${guess} }`;
}

const NAMES = { "user-select": "-webkit-user-select", "app-region": "--app-region", "-webkit-app-region": "--app-region", "-webkit-backdrop-filter": "backdrop-filter", "text-decoration": "-webkit-text-decoration" };

/** The same for styles in the markup. An expression in there stays in one piece, but the strings in it can be styles themselves. */
export function inlineForBrowsers(text, tree) {
  const source = text.original;
  const rewritten = ({ start, end, holes }) => {
    let css = "", at = start;
    holes.forEach((hole, i) => { css += `${source.slice(at, hole.start)}${HOLE}${i}${HOLE}`; at = hole.end; });
    return forBrowsers(css + source.slice(at, end), true).replace(/\uFDD0(\d+)\uFDD0/g, (_, i) => within(holes[i]));
  };
  const within = ({ start, end, inner }) => {
    let code = "", at = start;
    for (const part of strings(inner)) { code += source.slice(at, part.start) + rewritten(part); at = part.end; }
    return code + source.slice(at, end);
  };
  (function visit(node) {
    if (!node || typeof node !== "object") return;
    if (Array.isArray(node)) return node.forEach(visit);
    if (node.type === "StyleDirective" && node.value !== true && NAMES[node.name]) text.appendLeft(node.end, ` style:${NAMES[node.name]}${source.slice(node.start + `style:${node.name}`.length, node.end)}`);
    if (node.type === "Attribute" && node.name === "style" && node.value !== true) {
      const { start, end } = Array.isArray(node.value) ? { start: node.value[0].start, end: node.value.at(-1).end } : node.value;
      const made = Array.isArray(node.value) ? rewritten(texts(node.value)[0]) : within({ start, end, inner: node.value.expression });
      if (made !== source.slice(start, end)) text.overwrite(start, end, made);
    }
    for (const key in node) if (key !== "parent" && key !== "metadata" && key !== "loc") visit(node[key]);
  })(tree.fragment);
}
