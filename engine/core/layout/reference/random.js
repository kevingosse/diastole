// Random trees for `make.js random`. The same seed always gives the same tree. Values are picked so that something
// interesting happens often: small sizes that overflow, percentages of unknown sizes, limits that contradict each other.

/** Text properties a child takes from its parent. Fixtures hold computed styles, so they are written to every element. */
const INHERITED = ['font-size', 'line-height', 'letter-spacing', 'word-spacing', 'text-indent', 'text-align', 'text-transform', 'white-space-collapse', 'text-wrap-mode', 'word-break', 'overflow-wrap'];
const SIDES = ['top', 'right', 'bottom', 'left'];
const THEMES = ['block', 'inline', 'flex', 'grid', 'absolute', 'mixed'];

function generate(seed) {
  let state = seed * 2654435761 >>> 0;
  const random = () => {
    state = (state + 0x6d2b79f5) >>> 0;
    let t = state;
    t = Math.imul(t ^ (t >>> 15), t | 1);
    t ^= t + Math.imul(t ^ (t >>> 7), t | 61);
    return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
  };
  const chance = (p) => random() < p;
  const int = (from, to) => from + Math.floor(random() * (to - from + 1));
  const pick = (...list) => list[Math.floor(random() * list.length)];

  const theme = THEMES[seed % THEMES.length];
  const nodes = [];
  const most = int(3, 16);

  const px = (from, to) => (chance(0.12) ? `${(from + random() * (to - from)).toFixed(1)}px` : `${int(from, to)}px`);
  const length = (from, to) => {
    if (chance(0.2)) return `${pick(0, 5, 10, 25, 33.3, 50, 75, 100, 120)}%`;
    if (chance(0.06)) return `calc(${pick(10, 25, 50, 100)}% ${pick('+', '-')} ${int(0, 30)}px)`;
    if (chance(0.03)) return `${pick('min', 'max')}(${pick(20, 50, 100)}%, ${int(10, 120)}px)`;
    return px(from, to);
  };
  const size = (from, to) => (chance(0.12) ? pick('min-content', 'max-content', 'fit-content') : length(from, to));
  const word = () => 'abcdefghij'.slice(0, pick(1, 1, 2, 2, 3, 3, 4, 5, 7, 10));
  const words = (count) => Array.from({ length: count }, word).join(pick(' ', ' ', ' ', '  ', '-', '\n'));

  function sizes(css, { p = 0.35, limits = 0.12 } = {}) {
    if (chance(p)) css.width = size(0, 200);
    if (chance(p * 0.8)) css.height = size(0, 120);
    if (chance(limits)) css['min-width'] = size(0, 150);
    if (chance(limits)) css['max-width'] = size(10, 150);
    if (chance(limits)) css['min-height'] = size(0, 80);
    if (chance(limits)) css['max-height'] = size(5, 80);
    if (chance(0.06)) css['aspect-ratio'] = pick('1 / 1', '2 / 1', '1 / 2', '16 / 9', 'auto 3 / 2');
    if (chance(0.3)) css['box-sizing'] = 'border-box';
  }
  function edges(css, { margin = 0.3, padding = 0.25, border = 0.15 } = {}) {
    if (chance(margin)) for (const s of SIDES) if (chance(0.55)) css[`margin-${s}`] = chance(0.12) ? 'auto' : chance(0.15) ? `-${int(1, 20)}px` : length(0, 25);
    if (chance(padding)) for (const s of SIDES) if (chance(0.6)) css[`padding-${s}`] = length(0, 15);
    if (chance(border)) for (const s of SIDES) if (chance(0.7)) css[`border-${s}-width`] = `${int(1, 5)}px`;
  }
  function overflow(css, p = 0.08) {
    if (!chance(p)) return;
    css['overflow-x'] = css['overflow-y'] = pick('hidden', 'hidden', 'auto', 'scroll', 'clip');
    if (css['overflow-x'] !== 'clip' && chance(0.2)) css['overflow-y'] = pick('hidden', 'auto', 'scroll');
    if (css['overflow-x'] !== 'clip' && chance(0.1)) css['scrollbar-gutter'] = 'stable';
    if (chance(0.2)) css['--bar-w'] = pick('15px', '15px', '6px', '7.5px', '0px');
    if (chance(0.2)) css['--bar-h'] = pick('15px', '15px', '6px', '7.5px', '0px');
    if (chance(0.06)) css['scrollbar-width'] = pick('thin', 'none');
    if (chance(0.04)) css['scrollbar-color'] = 'red blue';
    // Boxes smaller than their scrollbars depend on how often Chromium lays them out.
    if (/auto|scroll/.test(css['overflow-x'] + css['overflow-y']) && chance(0.9)) { css['min-width'] = px(30, 60); css['min-height'] = px(30, 50); }
  }
  function text(css, p = 0.2) {
    if (chance(p)) css['font-size'] = pick('10px', '10px', '12px', '20px', '13.5px');
    if (chance(p)) css['line-height'] = pick('1', '1.5', '0.8', '24px', '2', 'normal');
    if (chance(p)) css['text-align'] = pick('center', 'right', 'justify', 'end', 'left');
    if (chance(p * 0.3)) css['letter-spacing'] = pick('1px', '-1px', '2.5px');
    if (chance(p * 0.2)) css['word-spacing'] = pick('5px', '-3px');
    if (chance(p * 0.2)) css['text-indent'] = pick('20px', '-10px', '10%');
    if (chance(p * 0.4)) css['white-space-collapse'] = pick('preserve', 'preserve-breaks');
    if (chance(p * 0.4)) css['text-wrap-mode'] = 'nowrap';
    if (chance(p * 0.3)) css['word-break'] = pick('break-all', 'break-word');
    if (chance(p * 0.3)) css['overflow-wrap'] = pick('anywhere', 'break-word');
  }
  const align = () => pick('start', 'end', 'center', 'stretch', 'flex-start', 'flex-end', 'baseline', 'baseline', 'normal');
  const distribute = () => pick('start', 'end', 'center', 'stretch', 'flex-start', 'flex-end', 'space-between', 'space-around', 'space-evenly', 'normal');
  function gaps(css) {
    if (chance(0.35)) css['row-gap'] = length(0, 20);
    if (chance(0.35)) css['column-gap'] = length(0, 20);
  }
  function flex(css) {
    if (chance(0.5)) css['flex-direction'] = pick('column', 'column', 'column', 'row-reverse', 'column-reverse');
    if (chance(0.35)) css['flex-wrap'] = pick('wrap', 'wrap', 'wrap-reverse');
    if (chance(0.4)) css['align-items'] = align();
    if (chance(0.3)) css['justify-content'] = distribute();
    if (chance(0.2)) css['align-content'] = distribute();
    gaps(css);
  }
  const breadth = () => pick('auto', 'auto', '1fr', '1fr', '2fr', '0.5fr', 'min-content', 'max-content', px(5, 80), px(5, 80), `${pick(10, 25, 50)}%`, `fit-content(${int(10, 60)}px)`);
  const track = () => (chance(0.3) ? `minmax(${pick('0px', '0px', 'auto', 'min-content', px(5, 50))}, ${pick('1fr', '1fr', '2fr', 'auto', 'max-content', px(20, 80))})` : breadth());
  // Nobody lines up baselines horizontally.
  const alignX = () => { const how = align(); return how === 'baseline' ? 'center' : how; };
  function tracks(css, name) {
    const list = Array.from({ length: int(1, 4) }, track);
    if (chance(0.15)) return void (css[name] = `repeat(${pick('auto-fill', 'auto-fit')}, ${pick(`minmax(${int(20, 70)}px, 1fr)`, `${int(20, 70)}px`, `minmax(${int(10, 30)}px, ${int(40, 80)}px)`)})`);
    css[name] = list.join(' ');
  }
  function grid(css) {
    if (chance(0.8)) tracks(css, 'grid-template-columns');
    if (chance(0.45)) tracks(css, 'grid-template-rows');
    if (chance(0.2)) css['grid-auto-rows'] = track();
    if (chance(0.15)) css['grid-auto-columns'] = track();
    if (chance(0.25)) css['grid-auto-flow'] = pick('column', 'row dense', 'column dense');
    if (chance(0.3)) css['align-items'] = align();
    if (chance(0.3)) css['justify-items'] = alignX();
    if (chance(0.2)) css['align-content'] = distribute();
    if (chance(0.2)) css['justify-content'] = distribute();
    gaps(css);
    // Chromium 156 spaces rows out twice when their container gets its height from an aspect ratio.
    if (css['aspect-ratio'] && /^space/.test(css['align-content'])) delete css['align-content'];
  }
  function item(css, around) {
    if (/flex/.test(around)) {
      if (chance(0.45)) { css['flex-grow'] = String(pick(0, 1, 1, 2, 0.5, 0.3)); css['flex-shrink'] = String(pick(0, 1, 1, 2, 0.5)); css['flex-basis'] = pick('auto', '0px', '0%', px(0, 100), '50%', 'content', 'min-content'); }
      if (chance(0.2)) css['align-self'] = align();
    } else if (/grid/.test(around)) {
      if (chance(0.25)) css['grid-column-start'] = pick('1', '2', '3', '-1', 'span 2', '-2');
      if (chance(0.2)) css['grid-column-end'] = pick('span 2', 'span 3', '-1', '3', '1');
      if (chance(0.2)) css['grid-row-start'] = pick('1', '2', 'span 2', '-1', '3');
      if (chance(0.15)) css['grid-row-end'] = pick('span 2', '-1', '2');
      if (chance(0.2)) css['align-self'] = align();
      if (chance(0.2)) css['justify-self'] = alignX();
    }
    if (chance(0.06)) css.order = String(int(-1, 2));
  }

  function add(up, tag, css, inherited) {
    const all = {};
    for (const p of INHERITED) if (css[p] ?? inherited[p]) all[p] = css[p] ?? inherited[p];
    if (all['line-height'] === 'normal') delete all['line-height'];
    nodes.push({ up, tag, css: { ...css, ...all } });
    return all;
  }

  /** Adds an input or a text area with the styles that browsers give them. */
  function field(up, around, css, inherited) {
    const area = chance(0.5);
    css.display = pick('inline-block', 'inline-block', 'block');
    sizes(css, { p: 0.3 });
    if (chance(0.2)) css.width = '100%';
    edges(css, { padding: 0.5, border: 0.4 });
    item(css, around);
    text(css, 0.1);
    css['overflow-x'] = css['overflow-y'] = area ? pick('auto', 'auto', 'auto', 'hidden', 'scroll') : 'clip';
    delete css['text-indent'];
    if (area) Object.assign(css, { 'white-space-collapse': 'preserve', 'overflow-wrap': 'break-word' });
    if (chance(0.5)) css['field-sizing'] = 'content';
    if (chance(0.2)) css['vertical-align'] = pick('middle', 'top', 'bottom');
    add(up, area ? 'textarea' : 'input', css, inherited);
    const attrs = area ? { rows: String(int(1, 4)), cols: String(int(1, 12)) } : { type: 'text', ...(chance(0.5) ? { size: String(int(1, 12)) } : {}) };
    const value = () => (area ? words(int(1, 8)) : words(int(1, 3)).replace(/\n/g, ' '));
    if (chance(0.4)) attrs.placeholder = value();
    Object.assign(nodes.at(-1), { text: chance(0.6) ? value() : '', attrs });
  }

  /** Adds a random element with its content below `up`. `around`: display of the parent. */
  function element(up, around, inherited, depth) {
    const css = {};
    const inLine = /^(inline|block|inline-block|flow-root)$/.test(around);
    const kinds = {
      block: ['block', 'block', 'block', 'block', 'flow-root', 'inline-block', 'inline'],
      inline: ['inline', 'inline', 'inline', 'inline-block', 'inline-block', 'block', 'inline-flex'],
      flex: ['flex', 'flex', 'block', 'block', 'inline-flex', 'inline-block'],
      grid: ['grid', 'grid', 'block', 'block', 'inline-grid'],
      absolute: ['block', 'block', 'flex', 'grid', 'inline', 'inline-block'],
      mixed: ['block', 'block', 'flex', 'flex', 'grid', 'inline', 'inline-block', 'inline-flex', 'contents', 'inline-grid'],
    }[theme];
    let display = depth === 0 && theme !== 'mixed' ? { block: 'block', inline: 'block', flex: 'flex', grid: 'grid', absolute: pick('block', 'flex', 'grid') }[theme] : pick(...kinds);
    if (around === 'inline' && display === 'block' && chance(0.7)) display = 'inline-block';
    if (display !== 'inline') css.display = display;

    if (chance(0.07) && depth > 0) {
      // A leaf with a size of its own.
      sizes(css, { p: 0.25 });
      edges(css);
      item(css, around);
      if (chance(0.4)) css['vertical-align'] = pick('middle', 'top', 'bottom');
      add(up, 'canvas', css, inherited);
      Object.assign(nodes.at(-1), { w: int(1, 60), h: int(1, 40) });
      return;
    }
    if (chance(0.05) && depth > 0) return void field(up, around, {}, inherited);
    const tag = chance(0.05) && depth > 0 && display !== 'contents' ? 'button' : 'div';
    if (display === 'inline') {
      if (chance(0.3)) edges(css, { margin: 0.5, padding: 0.5, border: 0.3 });
      if (chance(0.25)) css['vertical-align'] = pick('middle', 'top', 'bottom', 'sub', 'super', 'text-top', 'text-bottom', '5px', '-3px');
    } else if (display !== 'contents') {
      sizes(css, { p: depth === 0 ? 0.6 : 0.35 });
      edges(css);
      overflow(css);
      if (/inline-/.test(display) && chance(0.25)) css['vertical-align'] = pick('middle', 'top', 'bottom', 'super', '-5px');
      if (/flex/.test(display)) flex(css);
      if (/grid/.test(display)) grid(css);
      if (/block/.test(display) && chance(0.04)) css['align-content'] = pick('center', 'end');
    }
    if (display !== 'contents') item(css, around);
    text(css, theme === 'inline' ? 0.3 : 0.1);
    if (/block|flow-root/.test(display) && theme === 'inline' && chance(0.08)) { css['text-overflow'] = 'ellipsis'; css['overflow-x'] = css['overflow-y'] = 'hidden'; if (chance(0.7)) css['text-wrap-mode'] = 'nowrap'; }

    const placed = theme === 'absolute' ? 0.3 : theme === 'mixed' ? 0.1 : 0.03;
    if (depth > 0 && display !== 'contents' && chance(placed)) {
      css.position = pick('absolute', 'absolute', 'absolute', 'fixed');
      for (const s of SIDES) if (chance(0.4)) css[s] = length(-10, 60);
      if (display === 'inline') sizes(css);
    } else if (chance(theme === 'absolute' ? 0.3 : 0.06)) {
      css.position = 'relative';
      for (const s of SIDES) if (chance(0.15)) css[s] = length(-15, 15);
    }
    // The root of the case doesn't depend on the size of the window alone.
    if (depth === 0 && chance(0.5)) css.width = px(60, 400);

    const below = add(up, tag, css, inherited);
    const me = nodes.length - 1;
    const count = pick(0, 1, 1, 2, 2, 3, 3, 4, 6);
    for (let i = 0; i < count; i++) {
      if (nodes.length >= most) return;
      const wantsText = theme === 'inline' ? 0.55 : 0.25;
      if (chance(wantsText) || depth >= 4) nodes.push({ up: me, tag: '#text', text: (chance(0.2) ? ' ' : '') + words(pick(1, 1, 2, 3, 5, theme === 'inline' ? 12 : 2)) + (chance(0.3) ? ' ' : '') });
      else if (inLine && theme === 'inline' && chance(0.08)) { add(me, 'br', {}, below); }
      else element(me, display === 'contents' ? around : display, below, depth + 1);
    }
  }

  const first = { 'font-size': pick('10px', '10px', '10px', '16px') };
  const roots = theme === 'block' ? int(1, 3) : 1;
  for (let i = 0; i < roots; i++) element(-1, 'block', first, 0);
  leaveOut(nodes);
  return { name: `${theme} ${seed}`, width: pick(800, 400, 300), height: pick(600, 300), nodes };
}

/** Removes what the engine does differently on purpose, because nobody writes it. */
function leaveOut(nodes) {
  const displayOf = (n) => n.css.display ?? 'inline';
  // The parent as far as layout is concerned.
  const around = (n) => { let up = nodes[n.up]; while (up && displayOf(up) === 'contents') up = nodes[up.up]; return up; };
  for (const n of nodes) {
    if (!n.css) continue;
    const up = around(n);
    // Chromium lets reversed flex containers scroll into the empty room that `scrollbar-gutter` keeps.
    if (/reverse/.test(`${n.css['flex-direction']} ${n.css['flex-wrap']}`)) delete n.css['scrollbar-gutter'];
    // Placing an absolute box on the lines of a grid further out.
    if (/absolute|fixed/.test(n.css.position ?? '') && !up?.css.position) for (const p of ['grid-column-start', 'grid-column-end', 'grid-row-start', 'grid-row-end']) delete n.css[p];
    // `vertical-align` of an inline element with block-level boxes in it moves those without a height.
    if (!/^(block|flex|grid|flow-root)$/.test(displayOf(n))) continue;
    for (let at = up; at && displayOf(at) === 'inline'; at = around(at)) delete at.css['vertical-align'];
  }
}

module.exports = { generate };
