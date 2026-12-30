// Asks Chromium what it computes, for the tests of this package.
//
//   electron capture.js NAME...             measures fixtures again: NAME.json is read, rebuilt as a page and written back
//   electron capture.js --record NAME PAGE  makes a new fixture from a page: its stylesheets, elements and random changes
//
// A fixture holds stylesheets, a tree of elements, steps that change it at given times, and every computed value after
// each step. Values are always measured in a page rebuilt from the fixture, so it can't depend on anything it doesn't hold.
//
//   { width, height, moving, css, strings, props, fonts,
//     nodes:  [[id, parent, tag, { id, class, style, state, attrs, value }], ...]      in document order, tag "#" is text
//     steps:  [{ at, ops, values, boxes }, ...] }
//
//   ops:    ["class", id, "a b"] ["style", id, "..."] ["state", id, bits] ["attr", id, name, value or null] ["remove", id]
//           ["insert", id, parent, before, tag, {...}] ["move", id, parent, before]
//   values: [id, part, prop, string, prop, string, ...] with everything that isn't the default for one element (part 0),
//           for ::before, ::after, ::placeholder (1, 2, 3), for ::-webkit-scrollbar, its -track and its -thumb (4, 5, 6), or for
//           ::-webkit-slider-runnable-track and ::-webkit-slider-thumb (7, 8). [id, part, 0]: it isn't displayed any more.
//           Only what changed is listed.
//           The property "-bars" is the width of the vertical scrollbar and the height of the horizontal one, "-" where there is none.
//           "unknown" stands for what Chromium doesn't tell.
//           Default means: like the parent for inherited properties, `color` for the colours of borders, the initial value otherwise.
//   boxes:  [id, width, height] content boxes of containers
//           selected-color and selected-background are those of ::selection. Where that has no colour it's `currentcolor`.
//   fonts:  [family, weight, stretch, italic, ch, ex, cap, ascent, descent, line gap], the last six as fractions of the font size
const { app, BrowserWindow, nativeTheme } = require('electron');
const fs = require('fs'), path = require('path');

const PROPS = `color-scheme font-family font-size font-weight font-stretch font-style line-height color font-kerning
font-variant-ligatures font-variant-caps font-variant-numeric font-feature-settings white-space-collapse text-wrap-mode text-wrap-style
letter-spacing word-spacing text-indent text-align text-transform word-break overflow-wrap tab-size text-shadow text-underline-offset
visibility pointer-events user-select cursor caret-color accent-color scrollbar-color fill fill-opacity fill-rule clip-rule stroke stroke-opacity stroke-width
stroke-linecap stroke-linejoin stroke-miterlimit stroke-dasharray stroke-dashoffset -webkit-app-region
-webkit-text-fill-color -webkit-text-stroke-width -webkit-text-stroke-color paint-order selected-background selected-color text-anchor
display position box-sizing top right bottom left width height min-width min-height max-width max-height aspect-ratio
margin-top margin-right margin-bottom margin-left padding-top padding-right padding-bottom padding-left
border-top-style border-right-style border-bottom-style border-left-style border-top-width border-right-width border-bottom-width
border-left-width overflow-x overflow-y scrollbar-width scrollbar-gutter order flex-direction flex-wrap flex-grow flex-shrink flex-basis
align-items align-self align-content justify-items justify-self justify-content row-gap column-gap
grid-template-columns grid-template-rows grid-template-areas grid-auto-columns grid-auto-rows grid-auto-flow
grid-column-start grid-column-end grid-row-start grid-row-end vertical-align text-overflow -webkit-line-clamp field-sizing container-type
z-index object-fit object-position border-top-color border-right-color border-bottom-color border-left-color
border-top-left-radius border-top-right-radius border-bottom-right-radius border-bottom-left-radius background-color
background-image background-position-x background-position-y background-size background-repeat background-origin background-clip background-blend-mode
mask-image -webkit-mask-position-x -webkit-mask-position-y mask-size mask-repeat mask-origin mask-clip mask-composite
box-shadow outline-style outline-width outline-color outline-offset
text-decoration-line text-decoration-color text-decoration-style text-decoration-thickness
mix-blend-mode isolation will-change transform-origin transform-box perspective perspective-origin backface-visibility transform-style
filter backdrop-filter clip-path stop-color stop-opacity vector-effect touch-action appearance overscroll-behavior-y scroll-behavior
opacity transform translate rotate scale`.split(/\s+/);
const INHERITED = PROPS.indexOf('text-anchor') + 1;

// Everything in here runs inside the page.
function inPage(PROPS, INHERITED) {
  const SVG = 'http://www.w3.org/2000/svg';
  const STATES = [[1, 'hover'], [2, 'active'], [4, 'focus'], [8, 'focus-visible'], [16, 'focus-within'], [32, 'disabled'], [64, 'checked']];
  // As resolved by getComputedStyle: they contain currentcolor, are rounded to device pixels, or are lists without commas.
  const RESOLVED = new Set(PROPS.filter((p) => /color$|shadow$|border-.*-width|outline-width|^fill$|^stroke$|^filter$|backdrop-filter|-image$|^grid-auto-(rows|columns)$/.test(p)));
  const LIKE_COLOR = new Set(['border-top-color', 'border-right-color', 'border-bottom-color', 'border-left-color', 'outline-color', 'text-decoration-color', 'caret-color', '-webkit-text-fill-color', '-webkit-text-stroke-color']);
  const nodes = [];
  let probe, initial;
  // Range inputs with the two elements in their shadow trees.
  const sliders = new Map();

  // What the rules match that give ::selection a colour. For all others Chromium answers with the colour of some element above.
  const colored = [];
  function noteColored(rules) {
    for (const r of rules) {
      if (r.selectorText && r.style.color) for (const s of r.selectorText.split(/,(?![^(]*\))/)) if (s.includes('::selection')) colored.push(s.replace('::selection', '').trim() || '*');
      if (r.cssRules) noteColored(r.cssRules);
    }
  }

  const colors = new Map();
  /** Any colour as sRGB numbers, in a notation of the engine's own: r g b alpha, and whether it's a modern one. */
  function exact(text) {
    let known = colors.get(text);
    if (known === undefined) {
      probe.style.color = '';
      probe.style.color = `color(from ${text} srgb r g b / alpha)`;
      const m = /color\(srgb ([^ ]+) ([^ ]+) ([^ )]+)(?: \/ ([^)]+))?\)/.exec(getComputedStyle(probe).color);
      const number = (x) => (x === undefined ? 1 : x === 'none' ? 0 : +(+x).toFixed(5));
      known = m ? `-dia-color(${number(m[1])} ${number(m[2])} ${number(m[3])} ${number(m[4])} ${/^(rgba?|hsla?|hwb)\(/.test(text) ? 0 : 1})` : text;
      colors.set(text, known);
    }
    return known;
  }
  function exactColors(text) {
    let out = '', at = 0;
    for (const m of text.matchAll(/(?<![\w-])(rgba?|hsla?|hwb|oklch|oklab|lab|lch|color)\([^()]*\)/g)) { out += text.slice(at, m.index) + exact(m[0]); at = m.index + m[0].length; }
    return out + text.slice(at);
  }

  function read(e, part) {
    const style = getComputedStyle(e, part || undefined);
    const map = part ? null : e.computedStyleMap();
    const out = [];
    for (const p of PROPS) {
      let v;
      // Pseudo-elements take these from their element.
      if (p === 'selected-background') v = getComputedStyle(e, '::selection').backgroundColor;
      else if (p === 'selected-color') v = colored.some((s) => e.closest(s)) ? getComputedStyle(e, '::selection').color : 'currentcolor';
      else if (map && !RESOLVED.has(p)) { try { v = map.getAll(p).join(', '); } catch { v = style.getPropertyValue(p); } }
      else v = style.getPropertyValue(p);
      out.push(exactColors(v));
    }
    return out;
  }

  // Pseudo-elements have no computedStyleMap. While they have no box, getComputedStyle doesn't resolve their lengths.
  // `display: none` would start their animations again each time. With `contents` two properties can't be read.
  let hidden, moving;
  const LOST = /^(transform|perspective)-origin$/;
  const LENGTHS = /^(top|right|bottom|left|width|height|m(in|ax)-(width|height)|margin-.*|padding-.*|transform-origin|perspective-origin|line-height|(row|column)-gap|grid-template-.*)$/;

  /** The values of all elements: Map from "id part" to a list of [prop, value] that aren't the default. */
  function snapshot() {
    const out = new Map(), full = new Map();
    const parts = [];
    for (let i = 1; i < nodes.length; i++) {
      const e = nodes[i];
      if (!e || e.nodeType !== 1 || !e.isConnected) continue;
      const parent = i === 1 ? null : full.get(e.parentNode);
      if (i !== 1 && (!parent || parent[PROPS.indexOf('display')] === 'none')) continue;
      const v = read(e, '');
      full.set(e, v);
      noteFont(v);
      const own = differences(v, parent, i === 1);
      out.set(i + ' 0', own);
      if (v[PROPS.indexOf('display')] === 'none') continue;
      const known = (p) => v[PROPS.indexOf(p)];
      if (/auto|scroll/.test(known('overflow-x') + known('overflow-y')) && e.localName !== 'input') {
        const s = getComputedStyle(e);
        const bar = (size, inner, a, b) => Math.round(size - inner - parseFloat(s.getPropertyValue(a)) - parseFloat(s.getPropertyValue(b)));
        // Layout never gives a scrollbar more room than there is between the paddings.
        const room = (inner, a, b) => inner > parseFloat(s.getPropertyValue(a)) + parseFloat(s.getPropertyValue(b));
        const tall = room(e.clientWidth, 'padding-left', 'padding-right') && (known('overflow-y') === 'scroll' || (known('overflow-y') === 'auto' && e.scrollHeight > e.clientHeight));
        const wide = room(e.clientHeight, 'padding-top', 'padding-bottom') && (known('overflow-x') === 'scroll' || (known('overflow-x') === 'auto' && e.scrollWidth > e.clientWidth));
        if (e.clientWidth && e.clientHeight) own.push('-bars', `${tall ? bar(e.offsetWidth, e.clientWidth, 'border-left-width', 'border-right-width') : '-'} ${wide ? bar(e.offsetHeight, e.clientHeight, 'border-top-width', 'border-bottom-width') : '-'}`);
        if (known('scrollbar-width') === 'auto' && known('scrollbar-color') === 'auto') for (const [k, name] of [[4, '::-webkit-scrollbar'], [5, '::-webkit-scrollbar-track'], [6, '::-webkit-scrollbar-thumb']]) out.set(i + ' ' + k, differences(read(e, name), v, false));
      }
      const slider = e.type === 'range' && sliders.get(e);
      if (slider) for (const k of [7, 8]) out.set(i + ' ' + k, differences(read(slider[k - 7], ''), v, false));
      for (const [k, name] of [[1, '::before'], [2, '::after'], [3, '::placeholder']]) {
        const style = getComputedStyle(e, name);
        if (k < 3 ? style.content === 'none' || style.content === 'normal' : !(e.placeholder && e.value === '')) continue;
        // Elements that can't have any still have a style for them.
        if (k < 3 && !canHaveParts(e)) continue;
        parts.push([i, k, name, e, read(e, name), style.content]);
        noteFont(parts.at(-1)[4]);
      }
    }
    hidden.disabled = false;
    for (const [i, k, name, e, v, content] of parts) {
      const style = getComputedStyle(e, name);
      // Sizes of placeholders come from layout, and min-width: auto reads as 0px.
      const unknown = (p, value) => k === 3 || (/^min-/.test(p) && value === '0px');
      const lengths = PROPS.map((p, j) => { if (!LENGTHS.test(p)) return v[j]; if (moving && LOST.test(p)) return 'unknown'; const value = style.getPropertyValue(p); return unknown(p, value) ? (j < INHERITED ? full.get(e) : initial)[j] : value; });
      out.set(i + ' ' + k, [...differences(lengths, full.get(e), false), ...(k < 3 ? ['content', content] : [])]);
    }
    hidden.disabled = true;
    return out;
  }
  function canHaveParts(e) {
    if (e.namespaceURI === SVG || /^(img|canvas|textarea|select|video|iframe|br)$/.test(e.localName)) return false;
    return e.localName !== 'input' || e.type === 'checkbox' || e.type === 'radio';
  }
  function differences(v, parent, all) {
    const out = [];
    const color = v[PROPS.indexOf('color')];
    for (let j = 0; j < PROPS.length; j++) {
      const usual = j < INHERITED ? (parent ?? initial)[j] : initial[j];
      const like = LIKE_COLOR.has(PROPS[j]) ? color : usual;
      if (all || v[j] !== like) out.push(PROPS[j], v[j]);
    }
    return out;
  }

  // Units like ch depend on fonts, which not every machine has.
  const fonts = new Map();
  function noteFont(v) {
    const [family, , weight, stretch, style] = v.slice(1, 6);
    const key = [family, weight, stretch, style].join('|');
    if (fonts.has(key)) return;
    probe.style.cssText = `font: ${style} ${weight} 1000px ${family}; font-stretch: ${stretch}; line-height: normal`;
    // Fonts have whole numbers here, but each of them has its own.
    const canvas = document.createElement('canvas').getContext('2d');
    canvas.font = `${style} ${weight} 1000px ${family}`;
    const { fontBoundingBoxAscent: ascent, fontBoundingBoxDescent: descent } = canvas.measureText('x');
    const measure = (unit) => { probe.style.width = '1' + unit; return +(probe.computedStyleMap().get('width').value / 1000).toFixed(5); };
    fonts.set(key, [family, +weight, parseFloat(stretch), style !== 'normal', measure('ch'), measure('ex'), measure('cap'), ascent / 1000, descent / 1000, +(measure('lh') - (ascent + descent) / 1000).toFixed(5)]);
    probe.style.cssText = '';
  }

  function boxes() {
    const out = [];
    for (let i = 1; i < nodes.length; i++) {
      const e = nodes[i];
      if (!e || e.nodeType !== 1 || !e.isConnected) continue;
      const s = getComputedStyle(e);
      if (s.containerType === 'normal' || s.display === 'none' || s.width === 'auto') continue;
      const n = (p) => parseFloat(s.getPropertyValue(p)) || 0;
      let w = n('width'), h = n('height');
      if (s.boxSizing === 'border-box') {
        w -= n('padding-left') + n('padding-right') + n('border-left-width') + n('border-right-width');
        h -= n('padding-top') + n('padding-bottom') + n('border-top-width') + n('border-bottom-width');
      }
      const bar = (size, inner, a, b) => Math.max(0, Math.round(size - inner - n(a) - n(b)));
      if (s.boxSizing === 'border-box' || true) {
        w -= bar(e.offsetWidth, e.clientWidth, 'border-left-width', 'border-right-width');
        h -= bar(e.offsetHeight, e.clientHeight, 'border-top-width', 'border-bottom-width');
      }
      out.push([i, +w.toFixed(3), +h.toFixed(3)]);
    }
    return out;
  }

  function make(id, tag, x, parent) {
    let e;
    if (tag === '#') e = document.createTextNode('x');
    else if (id === 1) e = document.documentElement;
    else if (tag === 'body') e = document.body;
    else e = tag === 'svg' || (parent.namespaceURI === SVG && parent.localName !== 'foreignObject') ? document.createElementNS(SVG, tag) : document.createElement(tag);
    nodes[id] = e;
    if (tag === '#') return e;
    for (const [k, v] of Object.entries(x.attrs ?? {})) e.setAttribute(k, v);
    if (x.id) e.id = x.id;
    if (x.class) e.setAttribute('class', x.class);
    if (x.style) e.setAttribute('style', x.style);
    if (x.value !== undefined) e.value = x.value;
    if (x.state & 32) e.disabled = true;
    if (x.state & 64) { e.checked = true; if (tag === 'option') e.selected = true; }
    return e;
  }
  function build(fixture) {
    document.head.innerHTML = '';
    const sheet = (text) => { const s = document.createElement('style'); s.textContent = text; document.head.append(s); return s; };
    // The engine's elements all have this from the start.
    sheet(':where(*), :where(*)::before, :where(*)::after { box-sizing: border-box }');
    noteColored(sheet(fixture.css).sheet.cssRules);
    moving = fixture.moving;
    hidden = sheet(`*::before, *::after { display: ${moving ? 'contents' : 'none'} !important }`);
    hidden.disabled = true;
    for (const [id, parent, tag, x] of fixture.nodes) {
      const e = make(id, tag, x ?? {}, nodes[parent]);
      if (!e.isConnected) nodes[parent].append(e);
    }
    // Inside a shadow tree the rules of the page don't match.
    probe = document.createElement('i');
    const shadow = document.createElement('div');
    shadow.style.cssText = 'all: initial !important; display: none !important';
    document.head.append(shadow);
    const inner = shadow.attachShadow({ mode: 'open' });
    inner.append(probe);
    const plain = document.createElement('i');
    plain.style.cssText = 'all: initial';
    inner.append(plain);
    initial = read(plain, '');
  }

  function apply(op) {
    const [what, id, a, b, tag, x] = op;
    const e = nodes[id];
    if (what === 'class') { if (a) e.setAttribute('class', a); else e.removeAttribute('class'); }
    else if (what === 'style') { if (a) e.setAttribute('style', a); else e.removeAttribute('style'); }
    else if (what === 'attr') { if (b === null) e.removeAttribute(a); else e.setAttribute(a, b); }
    else if (what === 'remove') e.remove();
    else if (what === 'insert') nodes[a].insertBefore(make(id, tag, x ?? {}, nodes[a]), b ? nodes[b] : null);
    else if (what === 'move') nodes[a].insertBefore(e, b ? nodes[b] : null);
    else if (what === 'state') {
      if ('disabled' in e) e.disabled = !!(a & 32);
      if ('checked' in e) e.checked = !!(a & 64);
    }
  }

  // Transitions and animations run on the fixture's clock: all of them are paused, and stand where they would be by then.
  const clock = new Map();
  /** Whether the stylesheet pauses an animation. Once a script did that, the animation itself doesn't tell any more. */
  function stands(a) {
    if (!(a instanceof CSSAnimation)) return false;
    const s = getComputedStyle(a.effect.target, a.effect.pseudoElement);
    const names = s.animationName.split(', '), states = s.animationPlayState.split(', ');
    return states[names.indexOf(a.animationName) % states.length] === 'paused';
  }
  async function setTime(at) {
    for (let round = 0; round < 8; round++) {
      let changed = false;
      for (const a of document.getAnimations()) {
        let c = clock.get(a);
        // It begins in the step in which it first shows up.
        if (!c) clock.set(a, (c = { start: at, stood: null }));
        const still = stands(a);
        if (still && c.stood === null) c.stood = at - c.start;
        else if (!still && c.stood !== null) { c.start = at - c.stood; c.stood = null; }
        const local = (c.stood ?? at - c.start) * 1000;
        if (a.playState === 'finished') continue;
        if (local >= a.effect.getComputedTiming().endTime) { a.finish(); changed = true; }
        else if (a.playState !== 'paused' || Math.abs((a.currentTime ?? -1) - local) > 0.001) { a.pause(); a.currentTime = local; changed = true; }
      }
      if (!changed) break;
      await new Promise((r) => requestAnimationFrame(() => r()));
    }
  }

  /** The bits of `Node.state` as the page sees them. */
  function stateOf(e, forced) {
    let bits = forced ?? 0;
    if (e.localName !== 'svg' && e.disabled) bits |= 32; else bits &= ~32;
    if (e.checked || e.localName === 'option' && e.selected) bits |= 64; else bits &= ~64;
    if ((e.localName === 'input' || e.localName === 'textarea') && e.value === '') bits |= 128;
    return bits;
  }

  // Recording a page

  // Options only matter for pages that say so with <html data-options>.
  const SKIPPED = document.documentElement.dataset.options === undefined ? /^(script|style|link|meta|title|head|template|noscript|base|option|optgroup)$/ : /^(script|style|link|meta|title|head)$/;
  const NOISE = /^(d|points|src|srcset|href|xlink:href|xmlns.*|viewbox|x|y|x1|x2|y1|y2|cx|cy|r|rx|ry|dx|dy|offset|on.*|preserveaspectratio|alt|title|aria-label|aria-description|autocomplete|spellcheck|for|name|id|class|style|value|data-.*index|aria-(controls|labelledby|describedby))$/i;
  function record() {
    let css = '';
    for (const s of [...document.styleSheets, ...document.adoptedStyleSheets]) {
      const own = s.ownerNode?.textContent ?? '';
      css += (own.trim() ? own : [...s.cssRules].map((r) => r.cssText).join('\n')) + '\n';
    }
    const out = [];
    const walk = (e, parent) => {
      if (e.nodeType === 3) { if (e.data.trim() !== '') { out.push([out.length + 1, parent, '#']); } return; }
      if (e.nodeType !== 1 || SKIPPED.test(e.localName)) return;
      const x = {};
      if (e.id) x.id = e.id;
      const cls = e.getAttribute('class')?.trim().replace(/\s+/g, ' ');
      if (cls) x.class = cls;
      const style = e.getAttribute('style');
      if (style) x.style = style.replace(/url\("?(blob|data):[^)]*\)/g, 'url(x)');
      const attrs = {};
      for (const a of e.attributes) if (!NOISE.test(a.name) && a.value.length < 80) attrs[a.name.toLowerCase()] = a.value;
      if ('placeholder' in e && e.placeholder) attrs.placeholder = 'x';
      if (Object.keys(attrs).length) x.attrs = attrs;
      if (e.localName === 'input' || e.localName === 'textarea') x.value = e.type === 'checkbox' || e.type === 'radio' ? 'on' : e.value === '' ? '' : e.type === 'range' || e.type === 'number' ? e.value : 'x';
      const state = (e.disabled ? 32 : 0) | (e.checked || e.localName === 'option' && e.selected ? 64 : 0);
      if (state) x.state = state;
      const id = out.length + 1;
      out.push([id, parent, e.localName, x]);
      for (const c of e.childNodes) walk(c, id);
    };
    walk(document.documentElement, 0);
    return { css, nodes: out };
  }

  // Random changes that the stylesheet reacts to

  let seed = 1;
  const random = (n) => { seed = (Math.imul(seed, 1103515245) + 12345) >>> 0; return Math.floor(((seed >>> 8) / 0x1000000) * n); };
  const pick = (list) => list[random(list.length)];
  function selectorsOf(rules, out) {
    for (const r of rules) { if (r.selectorText) out.push(r.selectorText); if (r.cssRules && r.type !== 7) selectorsOf(r.cssRules, out); }
    return out;
  }
  const idOf = (e) => nodes.indexOf(e);
  const forced = new Map();
  /** Ops that make a random selector match, or stop matching. */
  function selectorChange(selectors) {
    for (let tries = 0; tries < 200; tries++) {
      const parts = pick(selectors).split(/,(?![^(]*\))/);
      const text = pick(parts).replace(/::?(before|after|placeholder|selection|backdrop|-webkit-[\w-]+(\([^)]*\))?)/g, '').trim();
      const spots = [...text.matchAll(/\.[\w-]+|:hover|:active|:focus-visible|:focus-within|:focus(?!-)|:checked|:disabled|\[[^\]]+\]/g)].filter((m) => !/^\.svelte-/.test(m[0]));
      if (!spots.length) continue;
      const spot = pick(spots);
      // Up to the end of the compound it's in, without the thing itself.
      let end = spot.index + spot[0].length;
      while (end < text.length && !/[\s>+~,)]/.test(text[end])) { if (text[end] === '(') { let open = 1; while (open && ++end < text.length) open += text[end] === '(' ? 1 : text[end] === ')' ? -1 : 0; } end++; }
      let rest = text.slice(0, spot.index) + text.slice(spot.index + spot[0].length, end);
      rest = rest.replace(/:(hover|active|focus-visible|focus-within|focus)(?![\w-])/g, '');
      let found = [];
      for (const t of [rest, rest + '*', rest.replace(/.*[\s>+~(]/, '') || '*']) { try { found = [...document.body.querySelectorAll(t)]; } catch {} if (found.length) break; }
      found = found.filter((e) => idOf(e) > 0);
      if (!found.length) continue;
      const e = pick(found), id = idOf(e);
      if (spot[0][0] === '.') {
        const list = (e.getAttribute('class') ?? '').split(/\s+/).filter(Boolean), name = spot[0].slice(1);
        const next = list.includes(name) ? list.filter((c) => c !== name) : [...list, name];
        return [['class', id, next.join(' ')]];
      }
      if (spot[0][0] === '[') {
        const m = /^\[([\w-]+)(?:[~|^$*]?=["']?([^"'\]]*)["']?)?/.exec(spot[0]);
        if (!m || m[1] === 'class' || m[1] === 'style') continue;
        return [['attr', id, m[1], e.hasAttribute(m[1]) ? null : m[2] ?? '']];
      }
      const bit = STATES.find((s) => ':' + s[1] === spot[0])[0];
      const now = forced.get(e) ?? stateOf(e, 0);
      if (bit === 32 || bit === 64) { if (!((bit === 32 ? 'disabled' : 'checked') in e)) continue; return [['state', id, (now ^ bit) & ~128]]; }
      const on = !(now & bit), ops = [];
      const bits = bit === 4 || bit === 8 ? (bit | 4 | (bit === 8 ? 8 : 0)) : bit;
      const up = bit === 1 || bit === 2 || bit === 16 || bit === 4 || bit === 8;
      for (let x = e; x && idOf(x) > 0; x = up ? x.parentNode : null) {
        const add = x === e ? bits | (bit === 4 || bit === 8 ? 16 : 0) : bit === 4 || bit === 8 || bit === 16 ? 16 : bits;
        const old = forced.get(x) ?? stateOf(x, 0);
        const next = on ? old | add : old & ~add;
        if (next !== old) ops.push(['state', idOf(x), next & ~128]);
      }
      return ops;
    }
    return [];
  }
  /** Ops that change a style attribute: often a custom property that is used, sometimes another one. */
  function styleChange(css) {
    const names = [...new Set([...css.matchAll(/var\(\s*(--[\w-]+)/g)].map((m) => m[1]))];
    const all = nodes.filter((e) => e && e.nodeType === 1 && e.isConnected && e !== document.documentElement);
    const styled = all.filter((e) => e.getAttribute('style'));
    const e = styled.length && random(3) ? pick(styled) : pick(all);
    let text = e.getAttribute('style') ?? '';
    const own = [...text.matchAll(/(--[\w-]+)\s*:\s*([^;]*)/g)];
    if (own.length && random(4)) {
      const [whole, name, value] = pick(own);
      const others = all.map((x) => x.style?.getPropertyValue(name)).filter((v) => v && v !== value);
      const changed = value.replace(/-?\d*\.?\d+/, (n) => String(+(+n * (0.25 + random(100) / 60)).toFixed(3)));
      const next = others.length && random(2) ? pick(others) : changed;
      text = text.replace(whole, `${name}: ${next}`);
    } else if (names.length && random(3)) {
      const name = pick(names);
      const declared = [...css.matchAll(new RegExp(name + '\\s*:\\s*([^;}]+)', 'g'))].map((m) => m[1].trim());
      const value = random(6) === 0 ? 'nonsense' : declared.length ? pick(declared) : pick(['12px', '0.4', '#c33', '30%', '1']);
      text = text.includes(name) ? text.replace(new RegExp(name + '\\s*:[^;]*;?'), '') : text + (text && !text.trim().endsWith(';') ? '; ' : '') + `${name}: ${value};`;
    } else {
      const extra = pick(['opacity: 0.4', 'color: rgb(200 30 60)', 'font-size: 19px', 'display: none', 'transform: translateX(4px) rotate(3deg)', 'width: 40%', 'display: flex', 'position: absolute', 'line-height: 2', 'overflow: auto', 'border: 2px solid', 'font-family: monospace', 'visibility: hidden']);
      text = text.includes(extra) ? text.replace(extra + ';', '') : text + (text && !text.trim().endsWith(';') ? '; ' : '') + extra + ';';
    }
    return [['style', idOf(e), text.trim()]];
  }
  let nextId = 0;
  function treeChange() {
    const all = nodes.filter((e) => e && e.nodeType === 1 && e.isConnected && e !== document.documentElement && e !== document.body);
    const e = pick(all), id = idOf(e);
    if (e.querySelectorAll('*').length > 40) return [];
    const what = random(3);
    if (what === 0) return [['remove', id]];
    if (what === 1) { const s = [...e.parentNode.childNodes].filter((x) => idOf(x) > 0 && x !== e); if (!s.length) return []; return [['move', id, idOf(e.parentNode), random(3) ? idOf(pick(s)) : 0]]; }
    // A copy of it next to it.
    const ops = [];
    const copy = (x, parent, before) => {
      if (x.nodeType === 3) { if (idOf(x) > 0) ops.push(['insert', ++nextId, parent, before, '#', {}]); return; }
      if (x.nodeType !== 1 || idOf(x) < 1) return;
      const about = {}, attrs = {};
      for (const a of x.attributes) if (a.name === 'class') about.class = a.value; else if (a.name === 'style') about.style = a.value; else if (a.name !== 'id') attrs[a.name] = a.value;
      if (Object.keys(attrs).length) about.attrs = attrs;
      const me = ++nextId;
      ops.push(['insert', me, parent, before, x.localName, about]);
      for (const c of x.childNodes) copy(c, me, 0);
    };
    copy(e, idOf(e.parentNode), random(2) ? id : 0);
    return ops;
  }
  /** With motion everything has to happen in one go, because each change of a style can start something. */
  function randomOps(css, moving) {
    if (!nextId) nextId = nodes.length - 1;
    const sheet = [...document.styleSheets].slice(1, 2);
    const selectors = selectorsOf([...sheet[0].cssRules], []).filter((s) => !/^(from|to|\d)/.test(s));
    const out = [];
    const n = moving ? 1 : 1 + random(3);
    for (let i = 0; i < n; i++) {
      const r = random(10);
      out.push(r < 6 ? selectorChange(selectors) : r < 9 ? styleChange(css) : treeChange());
      // Later ones look at what the earlier ones did.
      for (const op of out.at(-1)) { apply(op); if (op[0] === 'state') forced.set(nodes[op[1]], op[2]); }
    }
    return out.flat();
  }

  window.fixtures = { nodes, sliders, build, apply, snapshot, boxes, fonts: () => [...fonts.values()], setTime, record, randomOps, stateOf, forced, setSeed: (s) => { seed = s; }, nextId: () => nextId };
}

let win, dbg;
const run = (code) => win.webContents.executeJavaScript(code);
const call = (name, ...args) => run(`fixtures.${name}(${args.map((a) => JSON.stringify(a)).join(', ')})`);

async function open(page) {
  win?.destroy();
  win = new BrowserWindow({ show: false, width: 1200, height: 800, useContentSize: true, webPreferences: { offscreen: true, backgroundThrottling: false } });
  win.webContents.on('console-message', (e) => { if (process.env.LOG) console.error('page:', e.message ?? e); });
  if (page) await win.loadFile(path.resolve(page)); else await win.loadURL('data:text/html,<!doctype html><html><head></head><body></body></html>');
  await run(`(${inPage})(${JSON.stringify(PROPS)}, ${INHERITED})`);
}

async function useTools() {
  dbg = win.webContents.debugger;
  if (!dbg.isAttached()) { dbg.attach('1.3'); await dbg.sendCommand('DOM.enable'); await dbg.sendCommand('CSS.enable'); await dbg.sendCommand('DOM.getDocument', { depth: -1 }); }
}

/** Scripts can't see into the shadow tree of a range input, but the developer tools can hand out what's in there. */
async function findSliders() {
  const ids = await run(`fixtures.nodes.map((e, i) => e && e.type === 'range' && e.isConnected && !fixtures.sliders.has(e) ? i : 0).filter((i) => i)`);
  if (!ids.length) return;
  await useTools();
  for (const id of ids) {
    const { result } = await dbg.sendCommand('Runtime.evaluate', { expression: `fixtures.nodes[${id}]` });
    const { node } = await dbg.sendCommand('DOM.describeNode', { objectId: result.objectId, depth: -1, pierce: true });
    const found = [];
    const walk = (n) => { if (n.nodeType === 1) found.push(n); for (const c of n.children ?? []) walk(c); };
    for (const s of node.shadowRoots ?? []) walk(s);
    // A container, the track in it, and the thumb in that.
    if (found.length !== 3) throw new Error('a range input is built differently now');
    for (const n of found.slice(1)) {
      const { object } = await dbg.sendCommand('DOM.resolveNode', { backendNodeId: n.backendNodeId });
      await dbg.sendCommand('Runtime.callFunctionOn', { objectId: object.objectId, functionDeclaration: `function () { const e = fixtures.nodes[${id}]; fixtures.sliders.set(e, [...(fixtures.sliders.get(e) ?? []), this]); }` });
    }
  }
}

async function force(changes) {
  // Pseudo-classes that need a mouse or the keyboard are forced through the developer tools.
  await useTools();
  const list = [];
  for (const [id, bits] of changes) {
    const { result } = await dbg.sendCommand('Runtime.evaluate', { expression: `fixtures.nodes[${id}]` });
    if (!result.objectId) continue;
    const { nodeId } = await dbg.sendCommand('DOM.requestNode', { objectId: result.objectId });
    const names = ['hover', 'active', 'focus', 'focus-visible', 'focus-within'].filter((_, i) => bits & (1 << i));
    if (nodeId) list.push({ nodeId, forcedPseudoClasses: names });
  }
  await Promise.all(list.map((x) => dbg.sendCommand('CSS.forcePseudoState', x)));
}

/** Rebuilds the page of a fixture and measures every step. `random` makes that many steps on the way. */
async function measure(fixture, random) {
  await open(null);
  win.setContentSize(fixture.width, fixture.height);
  await run(`fixtures.build(${JSON.stringify({ css: fixture.css, nodes: fixture.nodes, moving: fixture.moving })})`);
  const strings = [], numbers = new Map(), known = new Map();
  const numberOf = (s) => { if (!numbers.has(s)) { numbers.set(s, strings.length); strings.push(s); } return numbers.get(s); };
  const propAt = new Map([...PROPS, 'content', '-bars'].map((p, i) => [p, i]));
  const bitsOf = new Map(fixture.nodes.filter((n) => n[3]?.state).map((n) => [n[0], n[3].state]));
  if (random) {
    await call('setSeed', random.seed);
    fixture.steps = [{ at: 0 }];
    for (let k = 1; k <= random.steps; k++) fixture.steps.push(random.seed ? { at: +(k * random.gap).toFixed(4), random: true } : { at: +(k * random.gap).toFixed(4) });
  }
  // States the page itself knows about.
  const states = await run(`fixtures.nodes.map((e, i) => e && e.nodeType === 1 ? [i, fixtures.stateOf(e, 0)] : null).filter((x) => x && x[1])`);
  for (const [id, bits] of states) { const n = fixture.nodes[id - 1]; n[3] ??= {}; n[3].state = bits; }

  for (const step of fixture.steps) {
    // What already moves goes on first.
    await call('setTime', step.at);
    if (step.random) {
      delete step.random;
      step.ops = await call('randomOps', fixture.css, fixture.moving);
    } else for (const op of step.ops ?? []) await run(`fixtures.apply(${JSON.stringify(op)})`);
    const changes = (step.ops ?? []).filter((o) => o[0] === 'state').map((o) => [o[1], o[2]]);
    if (changes.length) await force(changes);
    // Elements that are new or changed tell what else their state is.
    for (const op of step.ops ?? []) {
      if (op[0] === 'state') op[2] = await run(`fixtures.stateOf(fixtures.nodes[${op[1]}], ${op[2] & ~128})`);
      if (op[0] === 'insert' && op[4] !== '#') { const bits = await run(`fixtures.stateOf(fixtures.nodes[${op[1]}], 0)`); if (bits) op[5].state = bits; }
    }
    await findSliders();
    await call('setTime', step.at);
    const now = new Map(await run(`[...fixtures.snapshot()]`));
    step.values = [];
    for (const [key, list] of now) {
      const text = JSON.stringify(list);
      if (known.get(key) === text) continue;
      known.set(key, text);
      const [id, part] = key.split(' ').map(Number);
      step.values.push([id, part, ...list.map((s, i) => (i % 2 ? numberOf(s) : propAt.get(s)))]);
    }
    for (const key of [...known.keys()]) if (!now.has(key)) { known.delete(key); step.values.push([...key.split(' ').map(Number), 0]); }
    step.boxes = await run(`fixtures.boxes()`);
    if (!step.boxes.length) delete step.boxes;
    if (step.ops && !step.ops.length) delete step.ops;
  }
  fixture.strings = strings;
  fixture.fonts = await run('fixtures.fonts()');
  fixture.props = [...PROPS, 'content', '-bars'];
}

/** Readable differences between two versions, and one line per node and step. */
function write(name, fixture) {
  const list = (x) => '[\n' + x.map((y) => JSON.stringify(y)).join(',\n') + '\n]';
  const steps = fixture.steps.map((s) => `{"at": ${s.at}, "ops": ${JSON.stringify(s.ops ?? [])}, "boxes": ${JSON.stringify(s.boxes ?? [])}, "values": ${list(s.values)}}`);
  const text = `{"width": ${fixture.width}, "height": ${fixture.height}, "moving": ${!!fixture.moving}, "css": ${JSON.stringify(fixture.css)},\n"props": ${JSON.stringify(fixture.props)},\n"fonts": ${list(fixture.fonts)},\n"strings": ${list(fixture.strings)},\n"nodes": ${list(fixture.nodes)},\n"steps": [\n${steps.join(',\n')}\n]}\n`;
  fs.writeFileSync(path.join(__dirname, name + '.json'), text);
  console.log(name, (text.length / 1024).toFixed(0) + ' KB', fixture.nodes.length + ' nodes', fixture.steps.length + ' steps');
}

const STILL = '\n*, *::before, *::after { animation: none !important; transition: none !important }\n';

app.disableHardwareAcceleration();
// Closing one page to open the next must not end the program.
app.on('window-all-closed', () => {});
app.commandLine.appendSwitch('force-device-scale-factor', '1');
app.whenReady().then(async () => {
  nativeTheme.themeSource = 'light';
  const args = process.argv.slice(2);
  try {
    if (args[0] === '--record') {
      // NAME PAGE [steps] [seconds between steps; 0 turns all motion off] [seed; 0 changes nothing but the time] [seconds to wait first]
      const [, name, page, steps = '30', gap = '0', seed = '1', wait = '1.5'] = args;
      await open(page);
      await new Promise((r) => setTimeout(r, +wait * 1000));
      const { css, nodes } = await call('record');
      const fixture = { width: 1200, height: 800, moving: +gap > 0, css: +gap ? css : css + STILL, nodes };
      await measure(fixture, { steps: +steps, gap: +gap || 1, seed: +seed });
      write(name, fixture);
    } else {
      for (const name of args) {
        const fixture = JSON.parse(fs.readFileSync(path.join(__dirname, name + '.json'), 'utf8'));
        await measure(fixture, null);
        write(name, fixture);
      }
    }
  } catch (e) { console.log('failed:', e); }
  app.quit();
});
