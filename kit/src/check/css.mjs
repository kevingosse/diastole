// Checks styles, those in a <style> block and those in the markup: properties, values, at-rules, names that lead nowhere.
import * as standard from "css-tree";
import { AT_RULES, DISPLAY, FEATURES, PROPERTIES, PROPERTY_HINTS, PSEUDO_CLASSES, PSEUDO_ELEMENTS, PSEUDO_HINTS, REFUSED, VALUES } from "./rules.mjs";
import { nearest } from "./nearest.mjs";
import { HOLE, texts } from "../inline.mjs";
import { tooOpenForWebKit } from "../compile/browsers.mjs";

// Valid in every browser, but not in css-tree's grammar.
const csstree = standard.fork({
  types: {
    "circle()": "circle( [ <length-percentage> | closest-side | farthest-side | closest-corner | farthest-corner ]? [ at <position> ]? )",
    "ellipse()": "ellipse( [ [ <length-percentage> | closest-side | farthest-side ]{2} ]? [ at <position> ]? )",
  },
  properties: { "tab-size": "<number [0,∞]> | <length [0,∞]>" },
});

// css-tree's grammar lags behind these. Values that use them are left to the renderer's own parser.
const NEWER_SYNTAX = /\b(linear|color-mix|light-dark|if|sibling-index|sibling-count|calc-size|anchor-size|random|shape|contrast-color|env|sign|abs|round|mod|rem|pow|sqrt|hypot|exp|log|sin|cos|tan|atan2?|asin|acos)\(|\bfrom\s|\bin\s+(ok|srgb|hsl|hwb|lab|lch|xyz|display)|\bstretch\b|\bsuperellipse\b/;
const NEWER_PROPERTIES = new Set("text-box text-box-trim text-box-edge interpolate-size field-sizing animation-composition transition-behavior text-wrap text-wrap-mode text-wrap-style app-region -webkit-app-region container container-type container-name d r cx cy x y rx ry scrollbar-gutter mask -webkit-mask mask-composite -webkit-mask-composite font-variation-settings vector-effect text-anchor dominant-baseline fill stroke stroke-width stroke-dasharray stroke-dashoffset paint-order stop-color stop-opacity flood-color flood-opacity".split(" "));

/**
 * Looks at a stylesheet, or with `inline` at declarations from the markup, where a HOLE stands for each character of an expression.
 * @returns {{ problems, defined: Set, used: {name, at}[], keyframes: Set, globals: Set, animations: {name, at}[], classes: Set, inline }}
 * offsets count from the start of the file. globals: the keyframes that every component finds
 */
export function checkCss(text, offset, inline = false) {
  const result = { problems: [], defined: new Set(), used: [], keyframes: new Set(), globals: new Set(), animations: [], classes: new Set(), inline };
  const report = (code, at, message, fix) => result.problems.push({ code, at, message, fix });
  const tree = csstree.parse(text, {
    context: inline ? "declarationList" : "stylesheet", positions: true, parseCustomProperty: false,
    onParseError: (e) => {
      if (/^Unknown feature/.test(e.message)) return report("E_css_condition", offset + e.offset, e.message, `available: ${[...FEATURES.container].join(", ")}`);
      report("E_css_syntax", offset + e.offset, e.message);
    },
  });
  let inKeyframes = 0, inProperty = 0, inSelection = 0;
  const unknownPseudo = (kind, name, known, at) => report("E_css_selector", at, `${kind}${name} is not supported`, PSEUDO_HINTS[name] ?? (nearest(name, known) && `did you mean ${kind}${nearest(name, known)}?`));
  const unknownFeature = (kind, name, at) => {
    if (!name || FEATURES[kind]?.has(name.replace(/^(min|max)-/, "")) || name.startsWith("--")) return;
    report("E_css_condition", at, `@${kind} can't ask for '${name}'`, `available: ${[...(FEATURES[kind] ?? [])].join(", ")}`);
  };
  csstree.walk(tree, {
    enter(node) {
      const at = offset + (node.loc?.start.offset ?? 0);
      if (node.type === "Atrule") {
        if (/keyframes$/.test(node.name)) {
          inKeyframes++;
          const name = csstree.generate(node.prelude), global = name.replace(/^-global-/, "");
          result.keyframes.add(global);
          if (global !== name) result.globals.add(global);
        } else if (node.name === "property") {
          inProperty++;
          result.defined.add(csstree.generate(node.prelude));
        }
        if (!AT_RULES.has(node.name)) report("E_css_at_rule", at, `@${node.name} is not supported`, node.name === "import" ? "styles live in the component" : node.name === "font-face" ? "use installed fonts: system-ui, serif, monospace" : `available: ${[...AT_RULES].filter((r) => !r.startsWith("-")).map((r) => `@${r}`).join(" ")}`);
      }
      if (node.type === "ClassSelector") result.classes.add(node.name);
      // css-tree keeps the inside of :global(...) as raw text
      if (node.type === "Raw") for (const [, name] of node.value.matchAll(/\.([\w-]+)/g)) result.classes.add(name);
      if (node.type === "PseudoElementSelector" && !PSEUDO_ELEMENTS.has(node.name)) unknownPseudo("::", node.name, PSEUDO_ELEMENTS, at);
      // The old spelling of ::before and ::after has one colon.
      if (node.type === "PseudoClassSelector" && !PSEUDO_CLASSES.has(node.name) && !/^(before|after)$/.test(node.name)) unknownPseudo(":", node.name, PSEUDO_CLASSES, at);
      if (node.type === "Feature") unknownFeature(node.kind, node.name, at);
      if (node.type === "FeatureRange") for (const side of [node.left, node.middle, node.right]) if (side?.type === "Identifier") unknownFeature(node.kind, side.name, at);
      if (node.type === "FeatureFunction" && node.kind === "container") unknownFeature(node.kind, `${node.feature}()`, at);
      if (node.type === "Rule" && selects(node, "selection")) inSelection++;
      if (node.type === "PseudoClassSelector" && node.name === "lang" && !/^:lang\([a-z-]+\)$/i.test(csstree.generate(node))) report("E_css_selector", at, "this form of :lang() is not supported", "one language without quotes: :lang(de)");
      if (node.type === "AttributeSelector" && node.flags && node.flags !== "i") report("E_css_selector", at, `the flag '${node.flags}' is not supported`, "remove it, values are compared exactly unless there is an i");
      // Also in @supports: a condition that asks for what isn't there is always false.
      if (node.type === "Declaration" && !inProperty) declaration(node, at);
    },
    leave(node) {
      if (node.type === "Atrule" && /keyframes$/.test(node.name)) inKeyframes--;
      if (node.type === "Atrule" && node.name === "property") inProperty--;
      if (node.type === "Rule" && selects(node, "selection")) inSelection--;
    },
  });
  return result;

  function declaration(node, at) {
    const name = node.property, value = csstree.generate(node.value).trim();
    const valueAt = offset + (node.value.loc?.start.offset ?? node.loc.start.offset);
    const open = value.includes(HOLE); // then it's the preview that sees the rest
    for (const match of value.matchAll(/var\(\s*(--[\w-]+)(?![\w\uFDD0-])\s*(,)?/g)) if (!match[2]) result.used.push({ name: match[1], at });
    if (name.startsWith("--")) return void result.defined.add(name);
    if (name.includes(HOLE)) return;
    if (!PROPERTIES.has(name)) {
      const near = nearest(name, PROPERTIES);
      return report("E_css_property", at, `'${name}' is not supported`, PROPERTY_HINTS[name] ?? (near && `did you mean '${near}'?`));
    }
    if (name === "display" && !DISPLAY.has(value) && !open && !/var\(/.test(value)) return report("E_css_value", valueAt, `display: ${value} is not supported`, "use flex or grid");
    if (VALUES[name] && !VALUES[name].ok.has(value) && !open) return report("E_css_value", valueAt, `${name}: ${value} is not supported`, VALUES[name].hint);
    const plain = value.replace(/url\(\s*["']?(#?)[^)]*\)/g, "url($1)");
    for (const [properties, values, hint] of REFUSED) {
      const found = properties.test(name) && values.exec(plain);
      if (found) return report("E_css_value", valueAt, `${name}: ${found[0].trim()}${found[0].endsWith("(") ? ")" : ""} is not supported`, hint);
    }
    const counted = /\bsibling-(index|count)\(/.exec(plain);
    if (counted) report("W_css_macos_15", valueAt, `macOS 15 doesn't know ${counted[0]}) and skips this line`, "count in the markup instead: {#each items as item, i} <li style:--i={i}>, then var(--i)");
    if (name === "text-decoration" && tooOpenForWebKit(value)) report("W_css_macos_15", valueAt, "macOS 15 can't tell what these variables are, and draws no line", "write text-decoration-line, text-decoration-color and text-decoration-thickness");
    // The grammar below doesn't look at everything, but this is always a mistake. Only var(--x,) may end like that.
    if (/(^|[,(])\s*,|,\s*(\)|$)/.test(plain.replace(/"[^"]*"|'[^']*'/g, '""').replace(/var\(\s*--[\w-]+\s*,\s*\)/g, "x"))) return report("E_css_value", valueAt, `${name}: '${clip(value)}' is not a valid value`, "something is missing at a comma");
    if (name === "grid-template-areas" && new Set([...plain.matchAll(/"([^"]*)"|'([^']*)'/g)].map((row) => (row[1] ?? row[2]).trim().split(/\s+/).length)).size > 1) return report("E_css_value", valueAt, "grid-template-areas: the rows have different numbers of cells", "write a dot for an empty cell");
    if (inSelection && !/^(color|background|background-color)$/.test(name)) return report("E_css_property", at, `'${name}' does nothing in ::selection`, "only color and background count there");
    if (/url\(\s*["']?(https?:)?\/\//.test(value)) return report("E_css_value", valueAt, "remote addresses are not available", "the UI has no network. Import the file: import art from \"./art.png\"");
    if (name === "animation" || name === "animation-name") for (const animation of animationNames(value, name)) result.animations.push({ name: animation, at });
    if (/^font(-family)?$/.test(name) && !/\b(system-ui|(sans-)?serif|monospace|cursive|fantasy|math|inherit|initial|unset|revert|revert-layer)$/.test(value) && !open && !/var\([^()]*\)$/.test(value)) report("W_font_fallback", valueAt, `${name}: other systems may not have ${clip(value.split(",").at(-1).trim())}`, "end the list with system-ui, serif or monospace");
    if (/!\s*ie$|^expression\(/.test(value)) return report("E_css_value", valueAt, `${name}: ${value} is not valid`);
    if (open || /var\(/.test(value) || NEWER_SYNTAX.test(value) || NEWER_PROPERTIES.has(name)) return;
    const mismatch = csstree.lexer.matchProperty(name.replace(/^-webkit-(user-select|mask|mask-image|backdrop-filter|background-clip|appearance)$/, "$1"), node.value).error;
    if (mismatch && mismatch.name === "SyntaxMatchError") report("E_css_value", valueAt, `${name}: '${clip(value)}' is not a valid value`, /^-?[\d.]+$/.test(value) ? `add a unit: ${value}px` : mismatch.syntax && syntaxHint(mismatch.syntax));
  }
}

/** What's wrong with a style that a running UI gave to an element, or undefined. `understood`: whether the browser took it. */
export function checkValue({ name, value, understood }) {
  const broken = /NaN|undefined|Infinity|\[object /.exec(value);
  if (broken) return { message: `${name}: '${clip(value)}' comes from ${broken[0] === "[object " ? "an object" : `a value that is ${broken[0]}`}` };
  if (!PROPERTIES.has(name)) return name.startsWith("-") ? undefined : checkCss(`${name}:x`, 0, true).problems[0];
  return checkCss(`${name}:${value}`, 0, true).problems.find((p) => p.code.startsWith("E_")) ?? (understood ? undefined : { message: `${name}: '${clip(value)}' is not a valid value` });
}

/** Looks at the styles in an attribute: `style`, or `style:width`. Of an expression only what stands there: `open ? "none" : "flex"`. */
export function checkInline({ type, name, start, value }, source) {
  const found = [];
  const shown = (text) => text?.replace(/\uFDD0+|\b0{3,}(?=[a-z%])/g, "{...}");
  const look = (css, at) => {
    if (!css.trim()) return;
    const { problems, ...rest } = checkCss(css, at, true);
    found.push({ ...rest, problems: problems.map((p) => ({ ...p, message: shown(p.message), fix: shown(p.fix) })) });
  };
  // What has a unit is a number.
  const UNIT = /^(%|px|r?em|r?lh|ch|ex|[sld]?v(w|h|min|max)|cq(w|h|i|b|min|max)|deg|turn|rad|m?s|fr|pt)(?![\w-])/;
  const open = (from, to) => (UNIT.test(source.slice(to)) ? "0" : HOLE).repeat(to - from);
  // An escape or an entity is one letter in more than one character.
  const plain = (from, to) => source.slice(from, to).replace(/\\.|&#?\w+;/g, (all) => HOLE.repeat(all.length));
  const values = (property, node) => {
    for (const text of texts(node)) {
      let css = "", at = text.start;
      for (const hole of text.holes) { css += plain(at, hole.start) + open(hole.start, hole.end); at = hole.end; }
      css += plain(at, text.end);
      if (css.trim()) look(`${property}:${css}`, text.start - property.length - 1);
    }
  };
  const declarations = (node) => {
    for (const text of texts(node)) {
      let css = "", at = text.start;
      for (const hole of text.holes) {
        css += plain(at, hole.start);
        const after = source.slice(hole.end, text.end), whole = /^\s*(!\s*important\s*)?(;|$)/.test(after), property = whole && /(?:^|;)\s*([\w-]+)\s*:\s*$/.exec(css)?.[1];
        const alone = whole && /(^|;)\s*$/.test(css);
        if (alone) declarations(hole.inner);
        else if (property && (PROPERTIES.has(property) || property.startsWith("--"))) values(property, hole.inner);
        css += alone ? " ".repeat(hole.end - hole.start) : open(hole.start, hole.end);
        at = hole.end;
      }
      look(css + plain(at, text.end), text.start);
    }
  };
  if (type === "StyleDirective") {
    look(`${name}:${HOLE}`, start + "style:".length);
    if (value !== true && (PROPERTIES.has(name) || name.startsWith("--"))) values(name, value);
  } else if (value !== true) declarations(value);
  return found;
}

const selects = (rule, name) => csstree.find(rule.prelude, (n) => n.type === "PseudoElementSelector" && n.name === name) !== null;
const clip = (text) => (text.length > 60 ? `${text.slice(0, 57)}...` : text);
const syntaxHint = (syntax) => (syntax.length < 160 ? `expected ${syntax}` : undefined);

const ANIMATION_WORDS = /^(none|normal|reverse|alternate|alternate-reverse|forwards|backwards|both|infinite|running|paused|linear|ease|ease-in|ease-out|ease-in-out|step-start|step-end|initial|inherit|unset|replace|add|accumulate|auto|[\d.+-].*)$/;
function animationNames(value, property) {
  const flat = value.replace(/[\w-]+\((?:[^()]|\((?:[^()]|\([^()]*\))*\))*\)/g, " ");
  return flat.split(",").flatMap((part) => part.trim().split(/\s+/)).filter((word) => word && (property === "animation-name" ? word !== "none" : !ANIMATION_WORDS.test(word)) && /^[\w-]+$/.test(word));
}
