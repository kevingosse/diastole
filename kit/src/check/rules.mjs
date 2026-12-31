// What a UI may use. Anything that isn't listed is an error: nothing is ever silently ignored. What is listed works in Diastole's
// own engine, in Chromium (WebView2) and in WebKit (macOS, Linux). engine/core/css/fixtures/kit_values.mjs lists all of it, to ask them.

const words = (text) => new Set(text.trim().split(/\s+/));

export const PROPERTIES = words(`
display position inset top right bottom left inset-inline inset-block inset-inline-start inset-inline-end inset-block-start inset-block-end z-index
box-sizing width height min-width min-height max-width max-height aspect-ratio inline-size block-size min-inline-size max-inline-size min-block-size max-block-size
margin margin-top margin-right margin-bottom margin-left margin-inline margin-block margin-inline-start margin-inline-end margin-block-start margin-block-end
padding padding-top padding-right padding-bottom padding-left padding-inline padding-block padding-inline-start padding-inline-end padding-block-start padding-block-end
flex flex-grow flex-shrink flex-basis flex-direction flex-wrap flex-flow order gap row-gap column-gap
align-items align-self align-content justify-content justify-items justify-self place-items place-content place-self
grid grid-template grid-template-columns grid-template-rows grid-template-areas grid-auto-flow grid-auto-rows grid-auto-columns
grid-column grid-row grid-area grid-column-start grid-column-end grid-row-start grid-row-end
overflow overflow-x overflow-y overscroll-behavior scroll-behavior scrollbar-width scrollbar-color scrollbar-gutter
object-fit object-position vertical-align visibility
background background-color background-image background-size background-position background-position-x background-position-y background-repeat background-clip -webkit-background-clip background-origin
border border-top border-right border-bottom border-left border-width border-style border-color
border-top-width border-right-width border-bottom-width border-left-width border-top-color border-right-color border-bottom-color border-left-color
border-top-style border-right-style border-bottom-style border-left-style border-inline border-block border-inline-start border-inline-end border-block-start border-block-end
border-radius border-top-left-radius border-top-right-radius border-bottom-left-radius border-bottom-right-radius
outline outline-offset outline-color outline-width outline-style box-shadow opacity color accent-color caret-color
filter backdrop-filter -webkit-backdrop-filter mix-blend-mode isolation clip-path
mask mask-image -webkit-mask -webkit-mask-image mask-size mask-position mask-repeat mask-composite -webkit-mask-composite mask-clip mask-origin
transform transform-origin transform-style transform-box perspective perspective-origin backface-visibility translate rotate scale will-change
font font-family font-size font-weight font-style font-stretch font-variant font-variant-numeric font-variant-ligatures font-feature-settings font-variant-caps font-kerning font-optical-sizing
letter-spacing word-spacing line-height text-align text-transform text-indent text-wrap text-wrap-mode text-wrap-style text-rendering text-overflow text-shadow
text-decoration text-decoration-color text-decoration-line text-decoration-style text-decoration-thickness text-underline-offset
white-space word-break overflow-wrap hyphens -webkit-line-clamp -webkit-box-orient -webkit-text-fill-color -webkit-text-stroke -webkit-font-smoothing tab-size list-style list-style-type
transition transition-property transition-duration transition-timing-function transition-delay transition-behavior
animation animation-name animation-duration animation-timing-function animation-delay animation-iteration-count animation-direction animation-fill-mode animation-play-state animation-composition
cursor pointer-events user-select -webkit-user-select touch-action content appearance -webkit-appearance resize field-sizing
container container-type container-name color-scheme -webkit-app-region app-region
fill fill-opacity fill-rule clip-rule stroke stroke-width stroke-dasharray stroke-dashoffset stroke-linecap stroke-linejoin stroke-opacity stroke-miterlimit
paint-order stop-color stop-opacity vector-effect text-anchor
`);

const hints = (table) => Object.fromEntries(table.flatMap(([names, hint]) => names.split(" ").map((name) => [name, hint])));
export const PROPERTY_HINTS = hints([
  ["float", "use display: flex or grid"], ["clear", "floats don't exist here, use flex or grid"],
  ["all", "reset what matters: appearance: none; border: 0; padding: 0; background: none; font: inherit; color: inherit"],
  ["clip", "use clip-path: inset(50%)"], ["word-wrap", "write overflow-wrap"], ["-webkit-backface-visibility", "write backface-visibility"],
  ["line-clamp", "write it out: display: -webkit-box; -webkit-box-orient: vertical; -webkit-line-clamp: 2; overflow: hidden"],
  ["columns column-count column-width column-rule column-span column-fill", "use grid"],
  ["writing-mode", "text is horizontal only, rotate the element instead"], ["direction unicode-bidi", "text runs left to right only for now"],
  ["zoom", "use scale"], ["corner-shape", "use border-radius, or clip-path: path()"],
  ["offset offset-path offset-distance offset-rotate offset-anchor offset-position", "animate translate, or draw it in a canvas"],
  ["view-transition-name view-transition-class", "use animate:flip, in: and out:"],
  ["animation-timeline animation-range scroll-timeline view-timeline timeline-scope", "scroll-driven animation isn't available, use bind:scrollTop and style:--x={...}"],
  ["anchor-name position-anchor position-area position-try position-try-fallbacks position-visibility", "use position: absolute inside a parent with position: relative, or measure the anchor with getBoundingClientRect()"],
  ["shape-outside shape-margin", "use grid"], ["table-layout", "use grid with grid-template-columns"], ["border-collapse border-spacing caption-side empty-cells", "use grid with gap"],
  ["border-image border-image-source border-image-slice border-image-width mask-border", "use a background gradient behind a padded box"],
  ["background-blend-mode", "put the layer on a ::before with mix-blend-mode"], ["background-attachment", "a background moves with its element. For one that stays, use an element with position: fixed or sticky behind the rest"],
  ["counter-reset counter-increment counter-set", "number things in the markup: {#each items as item, i}{i + 1}"], ["quotes", "write the quotation marks into the text"],
  ["image-rendering", "images are always smooth"], ["-moz-osx-font-smoothing", "remove it, text is always smooth"],
  ["-webkit-tap-highlight-color", "remove it, there is no tap highlight"], ["-webkit-user-drag", "remove it, nothing can be dragged unless you make it so"],
  ["content-visibility contain-intrinsic-size contain", "remove it, what isn't visible costs nothing here"],
  ["break-inside break-before break-after page-break-inside page-break-before page-break-after orphans widows print-color-adjust -webkit-print-color-adjust", "remove it, nothing is printed"],
  ["-webkit-overflow-scrolling text-size-adjust -webkit-text-size-adjust forced-color-adjust font-synthesis font-display overflow-anchor", "remove it, it has no effect here"],
  ["-moz-appearance", "write appearance"], ["-ms-overflow-style", "write scrollbar-width: none"],
  ["scroll-snap-type scroll-snap-align scroll-snap-stop", "scroll to the item yourself: item.scrollIntoView({ behavior: \"smooth\", block: \"nearest\" })"],
  ["scroll-margin scroll-margin-top scroll-margin-bottom scroll-padding scroll-padding-top scroll-padding-bottom", "use item.scrollIntoView({ block: \"center\" }): then nothing that covers the edges, like a sticky header, can hide it"],
  ["interpolate-size", "use transition:slide, or animate grid-template-rows from 0fr to 1fr"],
  ["text-box text-box-trim text-box-edge", "set line-height: 1 and use padding"], ["text-underline-position text-decoration-skip-ink", "use text-underline-offset"],
  ["dominant-baseline", "write it as an attribute: <text dominant-baseline=\"middle\">"], ["font-variation-settings", "use font-weight and font-stretch, variable fonts follow them"],
  ...["r", "cx", "cy", "x", "y", "rx", "ry", "d"].map((name) => [name, `write it as an attribute: ${name}={value}. To move it, use Tween from "svelte/motion", or CSS transforms`]),
]);

/** Properties that exist with some values only. */
const EVERYWHERE = "inherit initial unset revert";
export const VALUES = {
  resize: { ok: words(`none ${EVERYWHERE}`), hint: "fields keep their size. Let one grow with field-sizing: content, or set its height from state" },
  "list-style": { ok: words(`none ${EVERYWHERE}`), hint: "lists have no markers here. Draw them with li::before" },
  "list-style-type": { ok: words(`none ${EVERYWHERE}`), hint: "lists have no markers here. Draw them with li::before" },
  hyphens: { ok: words(`manual ${EVERYWHERE}`), hint: "words only break at a &shy;. Use overflow-wrap: anywhere to break them everywhere" },
  "vector-effect": { ok: words(`none non-scaling-stroke ${EVERYWHERE}`), hint: "there is non-scaling-stroke" },
};

/** Values that CSS knows and we don't: [property, value, what to write instead]. The inside of url() is only kept when it starts with #. */
const VARIANTS = "normal|none|small-caps|all-small-caps|tabular-nums|proportional-nums|lining-nums|oldstyle-nums|slashed-zero|common-ligatures|no-common-ligatures|inherit|initial|unset|revert";
export const REFUSED = [
  [/^(?!content$)/, /\battr\(/, "set a variable in the markup, style:--x={value}, and use var(--x) here"],
  [/./, /\b(anchor|anchor-size|calc-size|random|device-cmyk)\(/, "use calc(), or a variable set in the markup: style:--x={value}"],
  [/^(?!grid)/, /\bfit-content\(/, "use fit-content, with max-width for the limit"],
  [/^grid/, /\b(subgrid|masonry)\b/, "give the inner grid tracks of its own"],
  [/^(align|justify|place)-/, /\b(last baseline|anchor-center|safe)\b/, "use start, center or end. With margin: auto on the child instead of center, the start of long content stays reachable"],
  [/^((min|max)-)?(width|height|inline-size|block-size)$|^flex/, /\bstretch\b/, "use 100%, or align-self: stretch in a flex or grid parent"],
  [/^flex/, /-webkit-/, "use auto, content or a length"],
  [/^position$/, /-webkit-sticky/, "write sticky"],
  [/^text-align$/, /match-parent/, "use inherit"],
  [/^place-content$/, /\bbaseline\b/, "use start"],
  [/^(background|mask|-webkit-mask)/, /\b(image|image-set|element|paint|cross-fade)\(|-webkit-(gradient|(repeating-)?(linear|radial)-gradient)\(/, "use linear-gradient(), radial-gradient(), conic-gradient() or an imported image"],
  [/^(-webkit-)?background/, /\b(fixed|local|border-area)\b/, "a background moves with its element. Put it on an element with position: fixed or sticky"],
  [/^(-webkit-)?mask/, /\b(luminance|no-clip|fill-box|stroke-box|view-box|margin-box)\b/, "masks work by transparency and refer to border-box, padding-box or content-box"],
  [/^-webkit-mask-composite$/, /\b(clear|copy|source-atop|destination-(atop|out)|add|subtract|intersect|exclude)\b/, "write mask-composite: add, subtract, intersect or exclude"],
  [/^-webkit-mask$/, /\b(add|subtract|intersect|exclude)\b/, "write mask, without -webkit-"],
  [/^(-webkit-)?mask/, /url\(#/, "in an <svg>, write it as an attribute: mask=\"url(#id)\""],
  [/^(-webkit-)?(backdrop-)?filter$/, /url\(/, "use blur(), drop-shadow(), brightness() and the other functions"],
  [/^clip-path$/, /-corner\b/, "use closest-side, farthest-side or a length"],
  [/^clip-path$/, /url\(|\bshape\(|\b(content|padding|border|margin|fill|stroke|view)-box\b/, "use inset(), circle(), ellipse(), polygon() or path(). In an <svg>, write clip-path=\"url(#id)\" as an attribute"],
  [/^content$/, /url\(|gradient\(|\b(target-counter|target-counters|target-text|leader)\(|^contents$/, "only text here. For a picture, use content: \"\" with a background and a size"],
  [/^cursor$/, /url\(/, "use a keyword like pointer, grab or none"],
  [/^text-overflow$/, /["'\s]|\bfade\b/, "use ellipsis, or fade the end out with mask-image"],
  [/^white-space$/, /\bpreserve-spaces\b/, "use pre-wrap, or replace the line breaks in the text"],
  [/^(border|outline)(?!.*radius)/, /\b(groove|ridge)\b/, "use solid, inset or outset. For two lines there is double, or a box-shadow"],
  [/^border(-\w+)*-radius$/, /\bsuperellipse\(/, "use round corners, or clip-path: path()"],
  [/^text-wrap/, /\bavoid-orphans\b/, "use pretty"],
  [/^word-break$/, /\bauto-phrase\b/, "use normal"],
  [/^font(-family)?$/, /\bgeneric\(/, "use system-ui, serif or monospace"],
  [/^outline/, /\bauto\b.*\bauto\b/, "name a colour, or leave it out"],
  [/^outline-color$/, /^auto$/, "name a colour"],
  [/^(transform|perspective)-origin$/, /^(top|bottom)\s+[-\d.]|^[-\d.]\S*\s+(left|right)\b/, "write the horizontal part first: left 0"],
  [/^touch-action$/, /\bpan-(left|right|up|down)\b/, "use pan-x or pan-y"],
  [/^text-indent$/, /\b(hanging|each-line)\b/, "use padding-left with a negative text-indent"],
  [/^text-transform$/, /\b(full-width|full-size-kana|math-auto)\b/, "write the text that way"],
  [/^text-decoration/, /\b(blink|spelling-error|grammar-error)\b/, "use underline with text-decoration-style: wavy, or an animation"],
  [/^font-variant/, new RegExp(`(?:^|\\s)(?!(?:${VARIANTS})(?:\\s|$))\\S+`), `there are ${VARIANTS.split("|").slice(1, 11).join(", ")}`],
  [/^font-feature-settings$/, /["'](?!(?:tnum|lnum|onum|zero|smcp|liga|clig|calt|kern)["'])[^"'\s,]+["']/, "there are tnum, lnum, onum, zero, smcp, liga, clig, calt and kern"],
  [/^font(-style)?$/, /\boblique\s+-?[\d.]+/, "use italic"],
  [/^font$/, /^(caption|icon|menu|message-box|small-caption|status-bar|-apple-system\S*)$/, "write size and family: 13px system-ui"],
  [/^scrollbar-gutter$/, /both-edges/, "use stable"],
  [/^transform-box$/, /content-box|stroke-box/, "use fill-box or view-box"],
  [/^visibility$/, /collapse/, "use hidden, or {#if}"],
  [/^(-webkit-)?user-select$/, /^(all|contain)$/, "use text"],
  [/^container/, /scroll-state/, "use bind:scrollTop"],
  [/^container/, /\bnormal\s+(size|inline-size)\b|\b(size|inline-size)\s+normal\b/, "leave normal out"],
  [/^(fill|stroke)$/, /context-(fill|stroke)|url\([^)]*\)\s*\S/, "name one colour or one gradient"],
  [/^(transition|animation)/, /\blinear\([^(),]*\)/, "linear() needs at least two points: linear(0, 0.7, 1)"],
  [/^animation/, /\b(scroll|view)\(/, "scroll-driven animation isn't available, use bind:scrollTop and style:--x={...}"],
  [/^mix-blend-mode$/, /plus-darker/, "use darken or multiply"],
  [/./, /\bcolor-mix\((?:(?:[^(),]|\([^()]*\))*,){3}/, "mix two colours, and the result with the third"],
  [/./, /\bdisplay-p3-linear\b/, "use display-p3 or srgb-linear"],
  [/^font-size$/, /^math$/, "name a size"],
  [/^font$/, /(^|\s)math(?=[\s"'\/])/, "name a size"],  // at the end it's a family
  [/./, /(^|[\s,(])-moz-|(^|\s)(min-)?intrinsic\b|^hand$|\b[xy]-(start|end)\b/, "no browser reads this any more"],
];

export const PSEUDO_CLASSES = words(`hover active focus focus-visible focus-within disabled enabled checked indeterminate placeholder-shown required optional read-only read-write link any-link
root empty first-child last-child only-child first-of-type last-of-type only-of-type nth-child nth-last-child nth-of-type nth-last-of-type is where not has lang dir global`);
const BY_STATE = "keep it in state: class={{ invalid: !ok }}";
export const PSEUDO_HINTS = {
  valid: BY_STATE, invalid: BY_STATE, "user-valid": BY_STATE, "user-invalid": BY_STATE, "in-range": BY_STATE, "out-of-range": BY_STATE,
  modal: "use {#if} and a class", "popover-open": "use {#if} and a class", open: "use a class: class={{ open }}", target: "use a class", visited: "use a class", fullscreen: "not available",
  horizontal: "scrollbars look the same in both directions", vertical: "scrollbars look the same in both directions",
  "-webkit-search-cancel-button": "search fields have no such button here, remove the rule", "-webkit-scrollbar-corner": "the corner is always empty, remove the rule",
  "-webkit-scrollbar-button": "there are no buttons once ::-webkit-scrollbar is styled, remove the rule", "-webkit-inner-spin-button": "number fields have no such buttons here, remove the rule", "-webkit-outer-spin-button": "number fields have no such buttons here, remove the rule",
  "-moz-range-thumb": "write ::-webkit-slider-thumb, it works everywhere here", "-moz-range-track": "write ::-webkit-slider-runnable-track, it works everywhere here", "-moz-range-progress": "paint the track with a gradient up to var(--value)",
  marker: "lists have no markers here. Draw them with li::before", backdrop: "put an element behind the dialog", "first-line": "wrap it in a span", "first-letter": "wrap it in a span", "file-selector-button": "not available",
};

/** Conditions of @media and @container, without min- and max-. */
export const FEATURES = {
  media: words("width height aspect-ratio orientation resolution prefers-color-scheme prefers-reduced-motion prefers-contrast hover any-hover pointer any-pointer"),
  container: words("width height inline-size block-size aspect-ratio orientation"),
};

export const DISPLAY = words("flex inline-flex grid inline-grid block inline inline-block none contents flow-root -webkit-box");
export const AT_RULES = words("keyframes -webkit-keyframes media container property layer supports starting-style");
export const PSEUDO_ELEMENTS = words("before after placeholder selection -webkit-scrollbar -webkit-scrollbar-thumb -webkit-scrollbar-track -webkit-slider-thumb -webkit-slider-runnable-track");

export const TAG_HINTS = {
  table: "use display: grid, with role=\"table\" for screen readers", tr: "use grid rows", td: "use grid cells", th: "use grid cells",
  thead: "use a grid header row", tbody: "use a grid container",
  iframe: "not available, the UI is a sandbox", video: "not available yet", audio: "the app plays sound, call one of its commands",
  details: "use $state and {#if}", summary: "use a button", template: "use {#snippet}", foreignObject: "place the HTML next to the svg, not inside",
  filter: "use CSS on the shape: filter: blur(4px) or drop-shadow(0 0 6px red)", marker: "draw the arrow head as a path of its own",
  progress: "use a div in a div, with style:width={`${percent}%`} and role=\"progressbar\"", meter: "use a div in a div, with style:width={`${percent}%`} and role=\"meter\"",
  q: "write the quotation marks into the text", object: "not available", embed: "not available", marquee: "use a CSS animation", center: "use display: grid; place-items: center",
};

export const GLOBAL_HINTS = {
  document: "there is no document. Use state and markup, bind:this for one element, <svelte:window> for keys",
  window: "there is no window object. Use <svelte:window onkeydown={...} bind:innerWidth={w} />",
  globalThis: "not available",
  localStorage: "not needed: $state survives when the UI is replaced. Lasting settings belong to the app, through its commands",
  sessionStorage: "not needed: $state survives when the UI is replaced",
  fetch: "the UI has no network. The app provides data and commands",
  XMLHttpRequest: "the UI has no network. The app provides data and commands",
  WebSocket: "the UI has no network. The app provides data and commands",
  navigator: "not available. isMac from \"ui\" tells the systems apart", location: "not available", history: "keep the current view in $state",
  alert: "use a dialog driven by $state", confirm: "use a dialog driven by $state", prompt: "use an input in a dialog driven by $state",
  requestAnimationFrame: "use a CSS transition or animation, Tween or Spring from \"svelte/motion\", or paint() from \"ui\" on a <canvas>",
  cancelAnimationFrame: "see requestAnimationFrame",
  getComputedStyle: "use bind:clientWidth, or a CSS variable you set yourself",
  matchMedia: "use @media in CSS, or reducedMotion and colorScheme from \"ui\"",
  ResizeObserver: "use bind:clientWidth and bind:clientHeight, or @container in CSS",
  IntersectionObserver: "use bind:scrollTop, or onscroll",
  MutationObserver: "react to state with $effect",
  Audio: "the app plays sound, call one of its commands", AudioContext: "the app plays sound, call one of its commands",
  Image: "use <img>", eval: "not available", Function: "not available", Worker: "not available", process: "this isn't Node", require: "use import",
};

export const MEMBER_HINTS = {
  querySelector: "use bind:this, or state", querySelectorAll: "use state and {#each}", closest: "put the handler on the element itself", matches: "use state",
  tagName: "to keep a shortcut away from a text field, stop the key there: onkeydown={(e) => e.stopPropagation()}", nodeName: "use state",
  addEventListener: "write onclick={...} on the element", removeEventListener: "write onclick={...} on the element",
  classList: "write class={{ on: condition }}", className: "write class={{ on: condition }}", style: "write style:--name={value} or style:width={value}",
  setAttribute: "write the attribute in the markup", getAttribute: "keep the value in state", dataset: "pass the value to the handler: onclick={() => pick(item.id)}",
  innerHTML: "write markup", textContent: "write {value} in the markup", innerText: "write {value} in the markup",
  appendChild: "use {#each}", append: "use {#each}", remove: "use {#if}", parentElement: "use bind:this on the parent", children: "use bind:this", firstChild: "use bind:this", nextSibling: "use state",
  animate: "use a CSS animation, a transition: directive, or Tween", getContext: "use {@attach paint((g, t, w, h) => ...)} from \"ui\"",
  drawImage: "images in canvases aren't available yet, layer an <img> above or below", getImageData: "pixels can't be read back",
  toBlob: "pixels can't be read back", toDataURL: "pixels can't be read back", filter: "put `filter` in the canvas element's CSS",
};

export const MODULES = {
  host: "app, and the app's types", ui: "paint, formatNumber, isMac, reducedMotion, colorScheme",
  svelte: "onMount, onDestroy, tick, untrack, getContext, setContext and types", "svelte/motion": "Tween, Spring, prefersReducedMotion",
  "svelte/transition": "fade, fly, slide, scale, blur, draw, crossfade", "svelte/animate": "flip", "svelte/easing": "every easing function",
  "svelte/reactivity": "SvelteMap, SvelteSet, SvelteDate",
};

/** Accessibility warnings that are wrong or pointless for a desktop UI. */
export const QUIET_WARNINGS = /const_tag_deprecated|^(a11y_(click_events_have_key_events|no_static_element_interactions|no_noninteractive_(element_interactions|tabindex|element_to_interactive_role)|interactive_supports_focus|autofocus|mouse_events_have_key_events|figcaption_\w+|media_has_caption)|css_unused_selector|slot_element_deprecated)$/;
