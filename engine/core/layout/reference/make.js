// Writes the fixtures. Run with Electron:
//   electron make.js cases [FILE.html] [OUT]        fixtures/cases.json, from cases.html
//   electron make.js random SEED COUNT [OUT]        fixtures/random.json
//   electron make.js pages LIST.json                one fixture per page: [{ name, file, width, height, script }]
//   electron make.js wpt DIR [OUT] [SUITE,...]      fixtures/wpt.json, from a checkout of Web Platform Tests
// SCALE=2 in the environment lays out at two device pixels per CSS pixel.
const { open, openBase, call, measureAll, run, fs, path } = require('./browser.js');
const { pack, write } = require('./pack.js');
const FIXTURES = path.join(__dirname, '..', 'fixtures');
const args = process.argv.slice(process.argv.findIndex((a) => a.endsWith('make.js')) + 1);

/** The characters that are squares in the Ahem font. Others come from some font of this computer, or have another width. */
function fontCharacters() {
  const b = fs.readFileSync(path.join(__dirname, 'Ahem.ttf')), out = new Set();
  const table = (name) => b.readUInt32BE(Array.from({ length: b.readUInt16BE(4) }, (_, i) => 12 + i * 16).find((o) => b.toString('latin1', o, o + 4) === name) + 8);
  const cmap = table('cmap'), at = cmap + b.readUInt32BE(cmap + 8), count = b.readUInt16BE(at + 6) / 2;
  const em = b.readUInt16BE(table('head') + 18), metrics = table('hmtx'), wide = b.readUInt16BE(table('hhea') + 34);
  for (let i = 0; i < count; i++) {
    const word = (list) => at + 14 + i * 2 + (list ? 2 + list * count * 2 : 0);
    const end = b.readUInt16BE(word(0)), start = b.readUInt16BE(word(1)), delta = b.readUInt16BE(word(2)), range = b.readUInt16BE(word(3));
    for (let c = start; c <= end && c < 0xffff; c++) {
      const glyph = range ? b.readUInt16BE(word(3) + range + (c - start) * 2) : (c + delta) & 0xffff;
      if (glyph && b.readUInt16BE(metrics + Math.min(glyph, wide - 1) * 4) === em) out.add(String.fromCharCode(c));
    }
  }
  // Browsers never give these a width.
  for (const c of '\u200c\u200d\u200e\u200f\u2060\u2061\u2062\u2063\u2064\ufeff') out.delete(c);
  // These steer line breaking, no font has them.
  for (const c of '\n\t\r \u00ad\u200b') out.add(c);
  return out;
}

/** Replaces what the Ahem font lacks. */
const onlyKnown = (nodes) => {
  const known = fontCharacters(), cased = nodes.some((n) => n.css?.['text-transform']);
  const fits = (c) => known.has(c) && (!cased || [...c.toUpperCase() + c.toLowerCase()].every((c) => known.has(c)));
  for (const n of nodes) if (n.text) n.text = [...n.text].map((c) => (fits(c) ? c : 'x')).join('');
  return nodes;
};

const snapshotHtml = (html, width, height) => {
  const stage = document.getElementById('stage');
  stage.style.cssText = `position:absolute;left:0;top:0;width:${width}px;height:${height}px;font-size:16px;line-height:normal`;
  stage.innerHTML = html;
  const shot = reference.snapshot(stage, { includeTop: false });
  stage.innerHTML = '';
  return shot;
};

async function finish(win, cases, file) {
  const results = await measureAll(win, cases);
  const size = write(file, pack(cases, results));
  console.log(`${path.basename(file)}: ${cases.length} cases, ${cases.reduce((n, c) => n + c.nodes.length, 0)} nodes, ${(size / 1024).toFixed(0)} KB`);
}

const commands = {
  async cases(from = path.join(__dirname, 'cases.html'), out = path.join(FIXTURES, 'cases.json')) {
    const win = await openBase();
    const cases = [];
    let group = '';
    for (const part of fs.readFileSync(from, 'utf8').split(/^(?=<!-- )/m)) {
      const m = part.match(/^<!-- (#?) ?(.*?) -->\n?([\s\S]*)$/);
      if (!m) continue;
      if (m[1] === '#') { group = m[2]; continue; }
      const { nodes, problems } = await call(win, snapshotHtml, m[3].replace(/\n\s*/g, ''), 800, 600);
      if (problems.length) console.log(`${group}/${m[2]}: uses ${problems.join(', ')}`);
      cases.push({ name: `${group}/${m[2]}`, width: 800, height: 600, nodes });
    }
    await finish(win, cases, out);
  },

  async random(seed, count, out = path.join(FIXTURES, 'random.json')) {
    const { generate } = require('./random.js');
    const win = await openBase();
    const cases = Array.from({ length: +count }, (_, i) => generate(+seed + i));
    await finish(win, cases, out);
  },

  async pages(list) {
    const base = await openBase();
    for (const p of JSON.parse(fs.readFileSync(list, 'utf8'))) {
      const win = await open(p.width, p.height);
      await win.loadFile(p.file);
      await call(win, async (wait) => {
        const still = document.createElement('style');
        still.textContent = '*,*::before,*::after{animation:none!important;transition:none!important;caret-color:transparent!important}';
        document.documentElement.append(still);
        // From kit/web/base.css. Rules of the page itself are stronger.
        const bars = document.createElement('style');
        bars.textContent = '::-webkit-scrollbar{width:10px;height:10px}';
        document.documentElement.prepend(bars);
        await document.fonts.ready;
        await new Promise((done) => setTimeout(done, wait));
      }, p.wait ?? 700);
      if (p.script) { await win.webContents.executeJavaScript(p.script); await call(win, () => new Promise((done) => setTimeout(done, 500))); }
      await win.webContents.executeJavaScript(fs.readFileSync(path.join(__dirname, 'page.js'), 'utf8'));
      const { nodes, problems } = await call(win, () => reference.snapshot(document.documentElement));
      if (problems.length) console.log(`${p.name}: uses ${problems.join(', ')}`);
      win.destroy();
      await finish(base, [{ name: p.name, width: p.width, height: p.height, nodes: onlyKnown(nodes) }], path.join(p.out ?? FIXTURES, `${p.name}.json`));
    }
  },

  async wpt(dir, out = path.join(FIXTURES, 'wpt.json'), suites) {
    const { collect } = require('./wpt.js');
    const base = await openBase();
    await finish(base, await collect(dir, onlyKnown, suites?.split(',')), out);
  },
};

run(async () => {
  const [name, ...rest] = args;
  if (!commands[name]) throw new Error('usage: electron make.js cases | random SEED COUNT | pages LIST | wpt DIR');
  await commands[name](...rest);
});
