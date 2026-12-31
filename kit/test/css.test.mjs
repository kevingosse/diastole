// What CSS the kit lets through. Whatever passes here has to work in the engine, in Chromium and in WebKit.
import assert from "node:assert/strict";
import { test } from "node:test";
import { checkCss } from "../src/check/css.mjs";
import { forBrowsers } from "../src/compile/browsers.mjs";

const problem = (css) => checkCss(css, 0).problems[0];

test("declarations that work", () => {
  for (const declaration of [
    "clip-path: circle(40%)", "clip-path: circle(0% at 50% 50%)", "clip-path: ellipse(60% closest-side at 50% 50%)", "clip-path: inset(0 round 12px)", "clip-path: polygon(0 0, 100% 0, 50% 100%)",
    "tab-size: 2", "width: fit-content", "width: calc(100% - var(--gap))", "grid-template-columns: repeat(auto-fill, minmax(180px, 1fr))", "grid-template-columns: fit-content(200px) 1fr",
    "background: color-mix(in oklch, red 20%, transparent)", "color: oklch(from var(--accent) calc(l + 0.1) c h)", "color: oklch(0.7 0.1 200 / 50%)", "background: conic-gradient(from 90deg, red, blue)",
    "font: italic 600 13px/1.4 system-ui, sans-serif", "font-variant-numeric: tabular-nums", "font-variant: small-caps tabular-nums", "font-feature-settings: 'tnum' 1, 'zero'", "font-style: oblique",
    "mask: linear-gradient(#000, transparent) padding-box", "mask-image: radial-gradient(circle at top, #000 40%, transparent)", "backdrop-filter: blur(12px) saturate(1.4)", "filter: drop-shadow(0 2px 4px #0008)",
    "content: attr(data-label)", 'content: "→"', "cursor: grab", "text-decoration: underline wavy red", "user-select: none", "visibility: hidden", "transform-box: fill-box", "scrollbar-gutter: stable",
    "background: url(./art.png) center / cover no-repeat", "fill: url(#shade)", "stroke: var(--line)", "animation: rise 0.4s cubic-bezier(0.2, 0.8, 0.2, 1) both", "transition: opacity 0.2s, translate 0.3s linear(0, 0.5, 1)",
    "-webkit-line-clamp: 2", "grid-template-areas: 'a a' 'b .'", "color: var(--x,)", "content: ',)'", "transform-origin: left 0", "outline: auto", "mask-composite: exclude",
    "place-items: center", "align-items: first baseline", "justify-content: space-between", "color-scheme: dark", "accent-color: teal", "animation-timing-function: steps(4, end)",
  ]) assert.equal(problem(`@keyframes rise { to { opacity: 1; } } a { ${declaration}; }`)?.message, undefined, declaration);
});

test("declarations that would do nothing", () => {
  for (const [declaration, hint] of [
    ["width: attr(data-w px)", "style:--x"], ["width: anchor-size(width)", "calc()"], ["width: fit-content(300px)", "max-width"], ["grid-template-columns: subgrid", "tracks of its own"], ["align-items: last baseline", "center"],
    ["justify-content: safe center", "margin: auto"], ["background: image-set('a.png' 1x)", "imported image"], ["background: -webkit-linear-gradient(red, blue)", "linear-gradient()"], ["background-attachment: fixed", "position: fixed"], ["all: unset", "appearance: none"], ["word-wrap: break-word", "overflow-wrap"], ["clip: rect(0 0 0 0)", "clip-path"],
    ["mask: url(#m)", "attribute"], ["mask-clip: no-clip", "border-box"], ["filter: url(#glow)", "blur()"], ["clip-path: url(#c)", "attribute"], ["clip-path: circle(40%) content-box", "polygon()"], ["content: url(./a.png)", "background"],
    ["cursor: url(./a.png), auto", "keyword"], ["font-variant-numeric: ordinal", "tabular-nums"], ["font-feature-settings: 'ss01'", "tnum"], ["font: caption", "system-ui"], ["font-style: oblique 10deg", "italic"],
    ["scrollbar-gutter: stable both-edges", "stable"], ["visibility: collapse", "hidden"], ["user-select: all", "text"], ["animation: rise 1s scroll()", "scrollTop"], ["mix-blend-mode: plus-darker", "darken"],
    ["background: color-mix(in srgb, red, blue, green)", "third"], ["width: -moz-fit-content", "no browser"], ["text-transform: full-width", "write"], ["text-indent: 1em hanging", "padding-left"], ["list-style: disc", "li::before"],
    ["list-style: var(--x)", "li::before"], ["resize: var(--x)", "field-sizing"], ["hyphens: none", "&shy;"], ["vector-effect: non-scaling-size", "non-scaling-stroke"], ["-webkit-mask-composite: copy, source-over", "exclude"],
    ["line-clamp: 2", "-webkit-line-clamp"], ["width: stretch", "100%"], ["flex: 1 1 stretch", "align-self"], ["touch-action: pan-left", "pan-x"], ["transform-origin: top 0", "horizontal"], ["-webkit-mask-composite: exclude", "write mask-composite"],
    ["-webkit-mask: linear-gradient(red 0 0) content-box exclude, linear-gradient(red 0 0)", "without -webkit-"], ["transition: opacity 1s linear(0)", "two points"], ["grid-template-areas: 'a b' 'a'", "dot"], ["background: linear-gradient(in oklch, red,)", "comma"],
    ["background: , color-mix(in oklch, red 30%, blue)", "comma"], ["container-type: normal size", "leave normal out"], ["position: -webkit-sticky", "sticky"], ["flex: -webkit-fill-available", "length"], ["text-align: match-parent", "inherit"], ["clip-path: circle(closest-corner)", "closest-side"], ["outline-color: auto", "colour"], ["place-content: baseline", "start"],
    ["color: color(display-p3-linear 1 0 0)", "srgb-linear"], ["font-size: math", "size"], ["text-overflow: 'more'", "ellipsis"], ["white-space: preserve-spaces", "pre-wrap"], ["border-radius: superellipse(2)", "clip-path"],
  ]) {
    const found = problem(`a { ${declaration}; }`);
    assert.ok(found, `${declaration} went through`);
    assert.ok(found.fix?.includes(hint), `${declaration}: ${found.message}, ${found.fix}`);
  }
});

test("selectors and conditions", () => {
  for (const css of [
    "a:hover:not(:disabled, .b):nth-child(2n + 1 of .c)::before { color: red; }", "a:has(> b:checked) + c:focus-visible { color: red; }", "a:before { content: \"\"; }", ":global(.x:hover) { color: red; }", "input:placeholder-shown { color: red; }",
    "::selection { color: red; background: blue; }", "a::-webkit-scrollbar-thumb:hover { background: red; }", "@media (prefers-reduced-motion: reduce) and (min-width: 400px) { a { color: red; } }", "@media (300px <= width < 600px) { a { color: red; } }",
    "@container side (min-width: 300px) { a { color: red; } }", "@container (inline-size > 40em) { a { color: red; } }", "@supports (backdrop-filter: blur(1px)) or (-webkit-backdrop-filter: blur(1px)) { a { color: red; } }", ":lang(de) { color: red; }", "[data-kind=card i] { color: red; }", "@media screen { a { color: red; } }",
  ]) assert.equal(problem(css)?.message, undefined, css);
  for (const [css, hint] of [
    ["input:invalid { color: red; }", "class={{"], ["a:visited { color: red; }", "class"], ["a:hovr { color: red; }", ":hover"], ["dialog::backdrop { color: red; }", "behind"], ["input::-moz-range-thumb { color: red; }", "::-webkit-slider-thumb"],
    ["::selection { text-shadow: none; }", "color and background"], ["@media (display-mode: standalone) { a { color: red; } }", "prefers-color-scheme"], ["@container style(--x: 1) { a { color: red; } }", "inline-size"], ["@container scroll-state(stuck: top) { a { color: red; } }", "inline-size"],
    ["@supports (grid-template-rows: masonry) { a { color: red; } }", "tracks of its own"], ["@supports not (animation-timeline: scroll()) { a { color: red; } }", "scrollTop"], [":lang(\"de-AT\") { color: red; }", ":lang(de)"], [":lang(en, de) { color: red; }", ":lang(de)"], ["[data-kind=card s] { color: red; }", "exactly"],
  ]) {
    const found = problem(css);
    assert.ok(found, `${css} went through`);
    assert.ok(found.fix?.includes(hint), `${css}: ${found.message}, ${found.fix}`);
  }
});

test("what macOS 15 doesn't know", () => {
  const found = problem("a { animation-delay: calc(sibling-index() * 40ms); }");
  assert.equal(found.code, "W_css_macos_15");
  assert.match(found.fix, /style:--i=\{i\}/);
  for (const [css, translated] of [
    ["text-decoration: underline", "text-decoration: underline"],
    ["text-decoration:none", "text-decoration:none"],
    ["text-decoration: var(--line)", "text-decoration: var(--line)"],
    ["text-decoration: underline var(--c)", "text-decoration: underline var(--c); @supports not (text-decoration: underline red) { text-decoration-line: underline; text-decoration-style: var(--c); text-decoration-color: var(--c); text-decoration-thickness: var(--c) }"],
    ["text-decoration: underline 2px color-mix(in oklab, var(--c), red)", "text-decoration-line: underline; text-decoration-style: solid; text-decoration-color: color-mix(in oklab, var(--c), red); text-decoration-thickness: 2px"],
    ["text-decoration: underline var(--c) var(--w)", "text-decoration: underline var(--c) var(--w)"],
    ["text-decoration: underline wavy red", "text-decoration-line: underline; text-decoration-style: wavy; text-decoration-color: red; text-decoration-thickness: auto"],
    ["text-decoration: 2px line-through", "text-decoration-line: line-through; text-decoration-style: solid; text-decoration-color: currentcolor; text-decoration-thickness: 2px"],
    ["text-decoration: color-mix(in oklch, red 30%, rgb(1 2 3 / 50%)) underline overline !important",
      "text-decoration-line: underline overline !important; text-decoration-style: solid !important; text-decoration-color: color-mix(in oklch, red 30%, rgb(1 2 3 / 50%)) !important; text-decoration-thickness: auto !important"],
    ["color: color-mix(red, blue)", "color: color-mix(in oklab, red, blue)"],
    ["color: color-mix( in oklch, red, blue)", "color: color-mix( in oklch, red, blue)"],
    ["user-select: none", "-webkit-user-select: none;user-select: none"],
  ]) {
    assert.equal(forBrowsers(css), translated);
    assert.equal(forBrowsers(`a { ${css}; color: red; }`), `a { ${translated}; color: red; }`);
  }
  assert.equal(problem("a { text-decoration: underline var(--c) var(--w); }").code, "W_css_macos_15");
  assert.equal(forBrowsers("text-decoration: underline var(--c, red)", true), "text-decoration-line: underline; text-decoration-style: var(--c, red); text-decoration-color: var(--c, red); text-decoration-thickness: var(--c, red)");
});
