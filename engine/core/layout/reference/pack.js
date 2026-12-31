// The fixture format, shared by every tool that writes one.
// { css: ["display:flex;gap:4px", ...], cases: [{ name, w, h, scale, nodes: [{ up, tag, css, text, nat, attrs, box, lines, scroll }] }] }
// `up` and `css` are indexes counted from 1, 0 means the root and no declarations. Fields at their default are left out.
const fs = require('fs');

function pack(cases, results) {
  const css = [], index = new Map(), scale = +(process.env.SCALE || 1);
  const idOf = (style) => {
    const text = Object.entries(style ?? {}).map(([k, v]) => `${k}:${v}`).join(';');
    if (text === '') return 0;
    if (!index.has(text)) { css.push(text); index.set(text, css.length); }
    return index.get(text);
  };
  const out = cases.map((c, i) => ({
    name: c.name, w: c.width, h: c.height, ...(scale === 1 ? {} : { scale }),
    nodes: c.nodes.map((n, k) => {
      const r = results[i][k], o = {};
      if (n.up >= 0) o.up = n.up + 1;
      if (n.tag !== 'div') o.tag = n.tag;
      const id = idOf(n.css);
      if (id) o.css = id;
      if (n.text) o.text = n.text;
      if (n.w !== undefined) o.nat = [n.w, n.h];
      if (n.attrs) o.attrs = Object.entries(n.attrs).map(([k, v]) => `${k}=${v}`);
      if (r.box) o.box = r.box;
      if (r.lines && r.lines.length) o.lines = r.lines;
      if (r.scroll) o.scroll = r.scroll;
      return o;
    }),
  }));
  return { css, cases: out };
}

/** One case per line, so that a diff shows which cases changed. */
function write(file, packed) {
  const body = `{"css":[\n${packed.css.map((s) => JSON.stringify(s)).join(',\n')}\n],"cases":[\n${packed.cases.map((c) => JSON.stringify(c)).join(',\n')}\n]}\n`;
  fs.writeFileSync(file, body);
  return body.length;
}

/** The trees of a fixture again, as `measure` takes them. */
function unpack(packed) {
  const parse = (text) => Object.fromEntries(text.split(';').map((d) => [d.slice(0, d.indexOf(':')), d.slice(d.indexOf(':') + 1)]));
  return packed.cases.map((c) => ({
    name: c.name, width: c.w, height: c.h,
    nodes: c.nodes.map((o) => ({
      up: (o.up ?? 0) - 1, tag: o.tag ?? 'div', ...(o.css ? { css: parse(packed.css[o.css - 1]) } : o.tag === '#text' ? {} : { css: {} }),
      ...(o.text ? { text: o.text } : {}), ...(o.nat ? { w: o.nat[0], h: o.nat[1] } : {}),
      ...(o.attrs ? { attrs: Object.fromEntries(o.attrs.map((a) => [a.slice(0, a.indexOf('=')), a.slice(a.indexOf('=') + 1)])) } : {}),
    })),
  }));
}

module.exports = { pack, write, unpack };
