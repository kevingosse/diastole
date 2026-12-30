// Makes failing cases small. Run with Electron:
//   electron shrink.js FIXTURE.json [HOW_MANY] [ONLY]     prints the smallest trees that still fail
// Every round tries many smaller versions of each case at once: Chromium measures them, `blood test` says which still fail.
// ONLY: names of the cases to look at, separated by commas.
const { openBase, measureAll, run, fs, path } = require('./browser.js');
const { pack, write, unpack } = require('./pack.js');
const { spawnSync } = require('child_process');
const args = process.argv.slice(process.argv.findIndex((a) => a.endsWith('shrink.js')) + 1);
const WORKSPACE = process.env.LAYOUT_WORKSPACE || path.join(__dirname, '..', '..');
const TRY = path.join(process.env.LAYOUT_TEMP || require('os').tmpdir(), 'shrink.json');

/** Names of the cases that fail, with what the test says about them. */
function failing(file) {
  const out = spawnSync('blood', [...(process.env.LAYOUT_DB ? ['--db', process.env.LAYOUT_DB] : []), 'test', 'layout', '--show-output', '-k', 'fixture'], {
    cwd: WORKSPACE, env: { ...process.env, BLOOD_NO_VERDICT_CACHE: '1', FIXTURE: file.replaceAll('\\', '/'), MOST: '1' }, encoding: 'utf8', windowsHide: true, maxBuffer: 1 << 28,
  });
  const text = out.stdout + out.stderr, found = new Map();
  if (!/ of \d+ cases/.test(text)) throw new Error(`the test didn't run:\n${text.slice(0, 3000)}`);
  let name = null;
  for (const line of text.split(/\r?\n/)) {
    if (/^\S.*[ /~]\d+$/.test(line)) { name = line; found.set(name, []); } else if (line.startsWith('  ') && name) found.get(name).push(line); else name = null;
  }
  return found;
}

const weight = (nodes) => nodes.reduce((n, o) => n + 12 + Object.keys(o.css ?? {}).length * 3 + (o.text?.length ?? 0) + Object.values(o.css ?? {}).join('').length / 20, 0);

function without(nodes, gone) {
  const index = new Map(), out = [];
  nodes.forEach((n, i) => { if (gone(i) || (n.up >= 0 && !index.has(n.up))) return; index.set(i, out.length); out.push({ ...n, up: n.up < 0 ? -1 : index.get(n.up) }); });
  return out;
}

function smaller(nodes, random) {
  const out = [];
  const change = (i, o) => nodes.map((n, k) => (k === i ? { ...n, ...o } : n));
  if (nodes.length > 1) for (let i = 0; i < nodes.length; i++) {
    out.push(without(nodes, (k) => k === i));
    // The node goes, its children stay.
    if (nodes[i].tag !== '#text' && nodes.some((n) => n.up === i)) out.push(without(nodes.map((n) => (n.up === i ? { ...n, up: nodes[i].up } : n)), (k) => k === i));
  }
  nodes.forEach((n, i) => {
    if (n.text && n.text.length > 1) for (const text of [n.text.slice(0, n.text.length >> 1), n.text.slice(n.text.length >> 1), n.text.slice(1), n.text.slice(0, -1), n.text.replace(/ +/, ' '), 'a']) if (text !== n.text) out.push(change(i, { text }));
    const names = Object.keys(n.css ?? {});
    if (names.length > 1) out.push(change(i, { css: {} }));
    for (const p of names) {
      const css = { ...n.css };
      delete css[p];
      out.push(change(i, { css }));
      const simple = { 'font-size': '10px', width: '100px', height: '50px' }[p] ?? (/^-?\d+(\.\d+)?px$/.test(n.css[p]) ? '10px' : /%/.test(n.css[p]) ? '50%' : null);
      if (simple && simple !== n.css[p]) out.push(change(i, { css: { ...n.css, [p]: simple } }));
    }
    if (n.tag === 'button') out.push(change(i, { tag: 'div' }));
  });
  for (let k = 0; k < 12; k++) out.push(nodes.map((n) => (n.css ? { ...n, css: Object.fromEntries(Object.entries(n.css).filter(() => random() < 0.8)) } : n)));
  return out;
}

const html = (nodes, up = -1) => nodes.map((n, i) => {
  if (n.up !== up) return '';
  if (n.tag === '#text') return n.text.replace(/\n/g, '\\n');
  const style = Object.entries(n.css ?? {}).map(([k, v]) => `${k}:${v}`).join(';');
  return `<${n.tag}${style ? ` style="${style}"` : ''}${n.w ? ` size=${n.w}x${n.h}` : ''}>${html(nodes, i)}</${n.tag}>`;
}).join('');

run(async () => {
  const [file, count = 8, only = ''] = args;
  const win = await openBase();
  const wrong = failing(path.resolve(file));
  let state = 1;
  const random = () => (state = (state * 48271) % 2147483647) / 2147483647;
  const cases = unpack(JSON.parse(fs.readFileSync(file, 'utf8'))).filter((c) => wrong.has(c.name) && (!only || only.split(',').includes(c.name))).sort((a, b) => weight(a.nodes) - weight(b.nodes)).slice(0, +count);
  console.log(`${wrong.size} cases fail`);
  let open = cases.map((c) => ({ ...c, says: wrong.get(c.name) }));
  const done = [];
  for (let round = 0; round < 40 && open.length; round++) {
    const tries = [];
    open.forEach((c, i) => smaller(c.nodes, random).forEach((nodes, k) => { if (weight(nodes) < weight(c.nodes) - 0.01) tries.push({ name: `${i}~${k}`, of: i, width: c.width, height: c.height, nodes }); }));
    if (!tries.length) break;
    write(TRY, pack(tries, await measureAll(win, tries)));
    const bad = failing(TRY);
    const next = [];
    open.forEach((c, i) => {
      const best = tries.filter((t) => t.of === i && bad.has(t.name)).sort((a, b) => weight(a.nodes) - weight(b.nodes))[0];
      if (best) next.push({ ...c, nodes: best.nodes, says: bad.get(best.name) }); else done.push(c);
    });
    open = next;
  }
  const seen = new Set();
  for (const c of [...done, ...open].sort((a, b) => weight(a.nodes) - weight(b.nodes))) {
    const text = html(c.nodes);
    if (seen.has(text)) continue;
    seen.add(text);
    console.log(`\n${c.name} (${c.width}x${c.height})\n${text}\n${c.says.join('\n')}`);
  }
});
