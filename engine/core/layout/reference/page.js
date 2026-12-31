// Runs inside Chromium. `snapshot` turns any page into a plain tree of computed styles; `measure` rebuilds such a tree
// from nothing but those styles and reports where Chromium puts every box and line. A fixture is the tree plus that report,
// so our engine gets exactly the input Chromium had.
(() => {
  // Every property layout reads. A value is left out of a fixture when it equals the initial one.
  const PROPS = [
    'display', 'position', 'box-sizing', 'float', 'clear', 'direction', 'writing-mode',
    'top', 'right', 'bottom', 'left',
    'width', 'height', 'min-width', 'min-height', 'max-width', 'max-height', 'aspect-ratio',
    'margin-top', 'margin-right', 'margin-bottom', 'margin-left',
    'padding-top', 'padding-right', 'padding-bottom', 'padding-left',
    'border-top-width', 'border-right-width', 'border-bottom-width', 'border-left-width',
    'overflow-x', 'overflow-y', 'scrollbar-width', 'scrollbar-color', 'scrollbar-gutter', 'container-type', 'contain', 'content-visibility',
    'order', 'flex-direction', 'flex-wrap', 'flex-grow', 'flex-shrink', 'flex-basis',
    'align-items', 'align-self', 'align-content', 'justify-items', 'justify-self', 'justify-content', 'row-gap', 'column-gap',
    'grid-template-columns', 'grid-template-rows', 'grid-template-areas', 'grid-auto-columns', 'grid-auto-rows', 'grid-auto-flow',
    'grid-column-start', 'grid-column-end', 'grid-row-start', 'grid-row-end',
    'vertical-align', 'text-overflow', '-webkit-line-clamp',
    'font-size', 'line-height', 'letter-spacing', 'word-spacing', 'text-indent', 'text-align', 'text-transform',
    'white-space-collapse', 'text-wrap-mode', 'text-wrap-style', 'word-break', 'overflow-wrap', 'tab-size',
    'transform-style', 'backface-visibility',
    'text-box-trim', 'column-count', 'column-width', 'zoom', 'field-sizing', 'hyphens', 'text-align-last', 'object-fit',
  ];
  const MISSING = ['float', 'clear', 'direction', 'writing-mode', 'column-count', 'column-width', 'zoom', 'text-box-trim', 'contain', 'content-visibility', 'text-align-last'];
  // Values that `dom.Style` can't express.
  const UNKNOWN = [
    [/^(align|justify)-/, /\b(last|safe|unsafe|flow-start|flow-end|anchor-center)\b/],
    [/^flex-wrap$/, /balance/], [/^flex-basis$/, /^content$/], [/^grid-template-(columns|rows)$/, /subgrid|masonry/],
    [/^(min-|max-)?(width|height)$|^flex-basis$|^(top|right|bottom|left)$/, /calc-size|anchor|fit-content\(/],
    [/^display$/, /^-webkit-(inline-)?box$|grid-lanes|masonry/], [/^text-wrap-style$/, /pretty/], [/^hyphens$/, /./], [/^white-space-collapse$/, /preserve-spaces/],
    [/^word-break$/, /auto-phrase/], [/^text-indent$/, /hanging|each-line/], [/^text-transform$/, /full|math/], [/^tab-size$/, /px|calc/], [/^text-align$/, /^-webkit-/], [/^scrollbar-gutter$/, /both-edges/],
  ];
  const BORDERS = ['top', 'right', 'bottom', 'left'];
  // Any of these makes an element the containing block of its fixed and absolute descendants.
  const LIFTS = ['transform', 'translate', 'rotate', 'scale', 'perspective', 'filter', 'backdrop-filter'];
  const SKIP = new Set(['SCRIPT', 'STYLE', 'HEAD', 'META', 'TITLE', 'LINK', 'NOSCRIPT', 'TEMPLATE', 'BASE', 'DATALIST', 'SOURCE', 'TRACK', 'OPTION']);
  // Elements our engine sizes like a picture. In a fixture they are canvases with the size Chromium gave them.
  const OPAQUE = new Set(['PROGRESS', 'METER', 'VIDEO', 'AUDIO', 'IFRAME', 'OBJECT', 'EMBED', 'TABLE', 'MATH', 'DETAILS', 'DIALOG-X', 'MARQUEE']);

  let initial = null;
  function readInitial() {
    const el = document.createElement('div');
    el.style.cssText = 'all:initial';
    document.body.append(el);
    const map = el.computedStyleMap();
    initial = {};
    for (const p of PROPS) initial[p] = (map.get(p) ?? '').toString();
    el.remove();
    for (const s of BORDERS) initial[`border-${s}-width`] = '0px';
  }

  function styleOf(get) {
    const out = {};
    for (const p of PROPS) {
      let v = get(p);
      if (v === undefined || v === null) continue;
      v = v.toString();
      if (p.startsWith('border-') && get(p.replace('-width', '-style')).toString() === 'none') v = '0px';
      // `dom.Style` has these in px. Percentages are of the font size.
      if (/^(letter|word)-spacing$/.test(p) && v.includes('%')) v = parseFloat(v.match(/-?[\d.]+(?=%)/)[0]) / 100 * parseFloat(get('font-size').toString()) + parseFloat(v.match(/-?[\d.]+(?=px)/)?.[0] ?? 0) + 'px';
      if (v !== initial[p]) out[p] = v;
    }
    if (LIFTS.some((p) => !['none', ''].includes((get(p) ?? 'none').toString())) || /transform|translate|filter|perspective|scale|rotate/.test((get('will-change') ?? '').toString())) out.transform = 'translate(0px)';
    if (out.display === 'list-item') out.display = 'block';
    // Our engine moves sticky boxes when it paints them.
    if (out.position === 'sticky') for (const side of BORDERS) delete out[side];
    // Clamping needs the old flexbox syntax, which computes to flow-root.
    if (out['-webkit-line-clamp']) {
      if (/^(inline-block|flow-root)$/.test(out.display) && get('-webkit-box-orient').toString() === 'vertical') out.display = out.display === 'inline-block' ? '-webkit-inline-box' : '-webkit-box';
      else delete out['-webkit-line-clamp'];
    }
    return out;
  }

  /** Notes the sizes that ::-webkit-scrollbar gives to the bars of an element, if they aren't 10 px. */
  function readBars(el, css) {
    if (!(css['overflow-x'] || css['overflow-y']) || css['scrollbar-width'] || css['scrollbar-color']) return;
    const bar = getComputedStyle(el, '::-webkit-scrollbar');
    const size = (v) => (bar.display === 'none' || v.endsWith('%') ? '0px' : v === 'auto' ? '15px' : v);
    if (size(bar.width) !== '10px') css['--bar-w'] = size(bar.width);
    if (size(bar.height) !== '10px') css['--bar-h'] = size(bar.height);
  }

  /** Absolute boxes always compute to a block, but where they would have been depends on what the author wrote. */
  function specifiedDisplay(el) {
    const before = el.getAttribute('style');
    el.style.setProperty('position', 'static', 'important');
    const display = getComputedStyle(el).display;
    if (before === null) el.removeAttribute('style'); else el.setAttribute('style', before);
    return display === 'list-item' ? 'block' : display;
  }

  const contentText = (v) => {
    if (!v || v === 'none' || v === 'normal') return null;
    const parts = v.match(/"(?:[^"\\]|\\.)*"|counters?\([^)]*\)/g);
    if (!parts) return '';
    return parts.map((p) => (p[0] === '"' ? JSON.parse(p.replace(/\\([0-9a-f]{1,6}) ?/gi, (_, h) => String.fromCodePoint(parseInt(h, 16)))) : '1')).join('');
  };

  /** The tree below `top` as nodes in document order: {up, tag, css, text, w, h, box}. */
  function snapshot(top, { includeTop = true } = {}) {
    readInitial();
    const pseudo = new Map();
    for (const el of [top, ...top.querySelectorAll('*')]) {
      for (const which of ['::before', '::after']) {
        const cs = getComputedStyle(el, which);
        const text = contentText(cs.content);
        if (text !== null && cs.display !== 'none') pseudo.set(el, { ...(pseudo.get(el) ?? {}), [which]: { text, display: cs.display } });
      }
    }
    // A pseudo-element without a box reports computed values instead of used ones.
    const hide = document.createElement('style');
    hide.textContent = '*::before,*::after{display:none!important}';
    const sizes = new Map();
    for (const el of top.querySelectorAll('*')) if (OPAQUE.has(el.tagName) || /^(INPUT|SELECT)$/.test(el.tagName)) sizes.set(el, contentSize(el));
    const styles = new Map();
    for (const el of [top, ...top.querySelectorAll('*')]) {
      if (el.namespaceURI === 'http://www.w3.org/2000/svg' && el.tagName !== 'svg') continue;
      const map = el.computedStyleMap();
      const css = styleOf((p) => map.get(p));
      if (/absolute|fixed/.test(css.position ?? '') && css.display !== 'none') css.display = specifiedDisplay(el);
      if (css.display === 'inline') delete css.display;
      readBars(el, css);
      styles.set(el, css);
    }
    document.documentElement.append(hide);
    for (const [el, both] of pseudo) for (const [which, p] of Object.entries(both)) {
      const cs = getComputedStyle(el, which);
      p.css = styleOf((k) => cs.getPropertyValue(k));
      delete p.css.display;
      if (p.display !== 'inline') p.css.display = p.display;
    }
    hide.remove();

    const nodes = [];
    const problems = new Set();
    const visit = (node, up) => {
      if (node.nodeType === 3) {
        if (node.data !== '') nodes.push({ up, tag: '#text', text: node.data });
        return;
      }
      if (node.nodeType !== 1 || SKIP.has(node.tagName)) return;
      const css = styles.get(node);
      if (!css || css.display === 'none') return;
      const me = nodes.length;
      const tag = node.tagName.toLowerCase();
      const entry = { up, tag: /^(fieldset|legend)$/.test(tag) ? tag : 'div', css };
      nodes.push(entry);
      const list = tag === 'select' && (node.multiple || node.size > 1);
      if (/table|ruby|math/.test(css.display ?? '') || OPAQUE.has(node.tagName) || list) {
        if (/table-|ruby/.test(css.display ?? '')) problems.add(css.display);
        const s = sizes.get(node) ?? contentSize(node);
        Object.assign(entry, { tag: 'canvas', w: s.w, h: s.h });
        css.display = /inline/.test(css.display ?? 'inline') ? 'inline-block' : 'block';
        for (const p of ['width', 'height', 'min-width', 'min-height', 'max-width', 'max-height']) delete css[p];
        return;
      }
      if (tag === 'br') { entry.tag = 'br'; return; }
      if (tag === 'img' || tag === 'canvas') { Object.assign(entry, { tag: 'canvas', w: tag === 'img' ? node.naturalWidth : node.width, h: tag === 'img' ? node.naturalHeight : node.height }); return; }
      if (tag === 'svg') {
        entry.tag = 'svg';
        entry.attrs = {};
        for (const a of ['viewBox', 'width', 'height', 'preserveAspectRatio']) if (node.hasAttribute(a)) entry.attrs[a] = node.getAttribute(a);
        return;
      }
      if (tag === 'input') {
        if (['file', 'image', 'date', 'datetime-local', 'month', 'week', 'time'].includes(node.type)) {
          const s = sizes.get(node);
          Object.assign(entry, { tag: 'canvas', w: s.w, h: s.h });
          for (const p of ['width', 'height']) delete css[p];
          return;
        }
        Object.assign(entry, { tag: 'input', text: node.value, attrs: { type: node.type } });
        for (const a of ['size', 'placeholder', 'data-track', 'data-thumb']) if (node.hasAttribute(a)) entry.attrs[a] = node.getAttribute(a);
        const look = getComputedStyle(node).appearance;
        if (look !== 'none') css.appearance = look;
        return;
      }
      if (tag === 'textarea') { Object.assign(entry, { tag: 'textarea', text: node.value, attrs: { rows: String(node.rows), cols: String(node.cols), ...(node.placeholder ? { placeholder: node.placeholder } : {}) } }); return; }
      if (tag === 'select') {
        Object.assign(entry, { tag: 'select', attrs: { labels: [...node.options].map((o) => o.label).join('\n'), chosen: String(node.selectedIndex) } });
        css.appearance = getComputedStyle(node).appearance;
        return;
      }
      if (tag === 'button') entry.tag = 'button';
      const extra = pseudo.get(node) ?? {};
      const add = (p) => { if (!p) return; nodes.push({ up: me, tag: 'div', css: p.css }); if (p.text) nodes.push({ up: nodes.length - 1, tag: '#text', text: p.text }); };
      add(extra['::before']);
      for (const c of node.childNodes) visit(c, me);
      add(extra['::after']);
    };
    if (includeTop) visit(top, -1); else for (const c of top.childNodes) visit(c, -1);
    // What our engine doesn't know is left out, so that Chromium doesn't use it either.
    for (const n of nodes) for (const p of MISSING) if (n.css?.[p]) { problems.add(`${p}: ${n.css[p]}`); delete n.css[p]; }
    for (const n of nodes) for (const [p, v] of Object.entries(n.css ?? {})) {
      if (UNKNOWN.some(([name, value]) => name.test(p) && value.test(v)) && !(p === 'display' && n.css['-webkit-line-clamp'])) problems.add(`${p}: ${v}`);
      if (p === 'justify-content' && /left|right/.test(v) && /column/.test(n.css['flex-direction'] ?? '')) problems.add(`${p}: ${v} in a column`);
    }
    return { nodes, problems: [...problems] };
  }

  function contentSize(el) {
    const cs = getComputedStyle(el), r = el.getBoundingClientRect(), n = (p) => parseFloat(cs.getPropertyValue(p)) || 0;
    const sum = (a, b) => n(`padding-${a}`) + n(`padding-${b}`) + n(`border-${a}-width`) + n(`border-${b}-width`);
    // The size of a canvas is a whole number.
    return { w: Math.max(0, Math.floor(r.width - sum('left', 'right'))), h: Math.max(0, Math.floor(r.height - sum('top', 'bottom'))) };
  }

  const cssText = (css) => Object.entries(css).map(([k, v]) => (/^border-.*-width$/.test(k) ? `${k}:${v};${k.replace('-width', '-style')}:solid` : k === '-webkit-line-clamp' ? `${k}:${v};-webkit-box-orient:vertical` : `${k}:${v}`)).join(';');

  // Scripts can't reach the parts of a slider: rules have to. They only work in Chromium when there's one rule per part.
  const PARTS = { 'data-track': '::-webkit-slider-runnable-track', 'data-thumb': '::-webkit-slider-thumb' };
  const partRules = document.createElement('style');
  document.head.append(partRules);

  /** Gives an input the parts its attributes describe. */
  function dressParts(input, attrs) {
    for (const [a, part] of Object.entries(PARTS)) if (attrs[a]) partRules.sheet.insertRule(`input[${a}=${JSON.stringify(attrs[a])}]${part}{${attrs[a]}}`);
  }

  function build(tree, width, height) {
    const root = document.createElement('div');
    root.className = 'root';
    while (partRules.sheet.cssRules.length) partRules.sheet.deleteRule(0);
    // The transform makes it the containing block of fixed boxes too, like the window.
    root.style.cssText = `position:absolute;left:0;top:0;width:${width}px;height:${height}px;display:block;transform:translate(0px)`;
    const made = [];
    for (const n of tree) {
      let el;
      if (n.tag === '#text') el = document.createTextNode(n.text);
      else if (n.tag === 'svg') {
        el = document.createElementNS('http://www.w3.org/2000/svg', 'svg');
        for (const [k, v] of Object.entries(n.attrs ?? {})) el.setAttribute(k, v);
      } else {
        el = document.createElement(n.tag);
        if (n.tag === 'canvas') { el.width = n.w; el.height = n.h; }
        for (const [k, v] of Object.entries(n.attrs ?? {})) el.setAttribute(k, v);
        if (n.tag === 'input' || n.tag === 'textarea') el.value = n.text ?? '';
        if (n.tag === 'select' && +n.attrs.chosen >= 0) {
          for (const label of n.attrs.labels.split('\n')) el.append(new Option(label));
          el.selectedIndex = +n.attrs.chosen;
        }
        if (n.tag === 'input') dressParts(el, n.attrs ?? {});
      }
      if (n.css) el.style.cssText = cssText(n.css);
      made.push(el);
      (n.up < 0 ? root : made[n.up]).append(el);
    }
    return { root, made };
  }

  const r2 = (v) => Math.round(v * 1000) / 1000;

  /** Lays a tree out in a box of the given size and returns, per node: box [x,y,w,h], lines [x,y,w,h,...], scroll [w,h,clientW,clientH]. */
  function measure(tree, width, height) {
    const { root, made } = build(tree, width, height);
    document.body.append(root);
    for (const el of made) if (el.scrollLeft || el.scrollTop) el.scrollTo(0, 0);
    const o = root.getBoundingClientRect();
    const rects = (list) => [...list].flatMap((r) => [r2(r.x - o.x), r2(r.y - o.y), r2(r.width), r2(r.height)]);
    const range = document.createRange();
    const out = tree.map((n, i) => {
      const el = made[i];
      if (n.tag === '#text') {
        range.selectNodeContents(el);
        return { lines: rects(range.getClientRects()) };
      }
      const list = el.getClientRects();
      if (list.length === 0) return {};
      const res = { box: rects([el.getBoundingClientRect()]) };
      const cs = getComputedStyle(el);
      if (cs.display === 'inline' && !/^(canvas|svg|input|textarea|select)$/.test(n.tag)) res.lines = rects(list);
      else if (cs.overflowX !== 'visible' || cs.overflowY !== 'visible') res.scroll = [el.scrollWidth, el.scrollHeight, el.clientWidth, el.clientHeight];
      return res;
    });
    root.remove();
    return out;
  }

  globalThis.reference = { snapshot, measure, build };
})();
