// Draws the cases of all fixtures again with the Chromium of an Electron, and replaces what they expect:
//   electron redraw.js [--dry]
// With --dry it only reports how much would change. To add cases, add them to a fixture first (with any alpha of the
// right size) and run this.
//
// A fixture is packed with deflate: JSON lines, an empty line, then one byte of alpha per pixel for every case.
// path-data.bin and lengths.bin have only lines: there the answers are in the JSON itself.
const { app, BrowserWindow } = require('electron');
const fs = require('fs'), os = require('os'), path = require('path'), zlib = require('zlib');

// Runs in the page.
function page() {
  const canvas = document.createElement('canvas');
  // This makes it use the software rasteriser.
  const ctx = canvas.getContext('2d', { willReadFrequently: true });
  window.draw = (c) => {
    canvas.width = c.w; canvas.height = c.h;
    ctx.setTransform(...c.m);
    const p = new Path2D(c.d);
    for (const [name, ...args] of c.ops || []) p[name](...args);
    if (c.kind === 'stroke') {
      ctx.lineWidth = c.width; ctx.lineCap = c.cap; ctx.lineJoin = c.join; ctx.miterLimit = c.miter;
      ctx.setLineDash(c.dash || []); ctx.lineDashOffset = c.offset || 0;
      ctx.stroke(p);
    } else ctx.fill(p, c.rule);
    return new Uint8Array(ctx.getImageData(0, 0, c.w, c.h).data.filter((_, i) => i % 4 === 3));
  };
  const svg = document.createElementNS('http://www.w3.org/2000/svg', 'svg');
  document.documentElement.appendChild(svg);
  const withPath = (d, use) => {
    const e = document.createElementNS(svg.namespaceURI, 'path');
    e.setAttribute('d', d);
    svg.appendChild(e);
    try { return use(e); } finally { e.remove(); }
  };
  // Path data as Chromium writes it: absolute, and only as far as it could read it.
  window.normal = (d) => withPath(d, (e) => /^path\("(.*)"\)$/.exec(getComputedStyle(e).d)?.[1] ?? '');
  window.measure = (d, shares) => withPath(d, (e) => {
    const length = e.getTotalLength(), b = e.getBBox();
    return { length, box: [b.x, b.y, b.width, b.height], at: shares.flatMap((s) => { const p = e.getPointAtLength(s * length); return [p.x, p.y]; }) };
  });
}

const round = (v, k) => Math.round(v * k) / k;
const dry = process.argv.includes('--dry');

async function redraw(run, name) {
  const file = path.join(__dirname, name), data = zlib.inflateRawSync(fs.readFileSync(file));
  const end = data.indexOf('\n\n') + 2;
  const cases = data.toString('utf8', 0, end - 2).split('\n').map((line) => JSON.parse(line));
  const call = async (code) => { const out = []; for (let i = 0; i < cases.length; i += 50) out.push(...await run(`(${JSON.stringify(cases.slice(i, i + 50))}).map(${code})`)); return out; };
  let rest = Buffer.alloc(0), changed = 0;
  if (name === 'path-data.bin') {
    (await call('(c) => normal(c.d)')).forEach((v, i) => { if (cases[i].chromium !== v) changed++; cases[i].chromium = v; });
  } else if (name === 'lengths.bin') {
    (await call('(c) => measure(c.d, [0, 0.13, 0.35, 0.5, 0.77, 1])')).forEach((v, i) => {
      const now = { d: cases[i].d, length: round(v.length, 1e4), box: v.box.map((x) => round(x, 1e4)), at: v.at.map((x) => round(x, 1e3)) };
      if (JSON.stringify(now) !== JSON.stringify(cases[i])) changed++;
      cases[i] = now;
    });
  } else {
    rest = Buffer.concat((await call('draw')).map((a) => Buffer.from(a)));
    for (let i = 0; i < rest.length; i++) if (rest[i] !== data[end + i]) changed++;
  }
  console.log(`${name}: ${cases.length} cases, ${changed} ${rest.length ? `of ${rest.length} pixels` : 'answers'} changed`);
  if (!dry && changed) fs.writeFileSync(file, zlib.deflateRawSync(Buffer.concat([Buffer.from(cases.map((c) => JSON.stringify(c)).join('\n') + '\n\n'), rest]), { level: 9 }));
}

// Electron still holds this folder when it quits, so the next run clears it.
const profile = path.join(os.tmpdir(), 'redraw-fixtures');
fs.rmSync(profile, { recursive: true, force: true });
app.setPath('userData', profile);
app.disableHardwareAcceleration();
app.on('window-all-closed', () => {});
app.whenReady().then(async () => {
  const w = new BrowserWindow({ show: false });
  let failed = false;
  try {
    await w.loadURL('data:text/html,<!doctype html><title>redraw</title>');
    const run = (code) => w.webContents.executeJavaScript(code);
    await run(`(${page})()`);
    for (const name of fs.readdirSync(__dirname).filter((n) => n.endsWith('.bin')).sort()) await redraw(run, name);
  } catch (e) { console.error(e); failed = true; }
  w.destroy();
  app.exit(failed ? 1 : 0);
});
