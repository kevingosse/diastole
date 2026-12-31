// Random strings and where Chromium lets a line end in them. Run with Electron:
//   electron breaks.js [COUNT] [OUT]                fixtures/breaks.json
// Every string is laid out 0 px wide, so that a line ends wherever it may. Result: { text, at } with one digit per character:
// 1 when a line can begin there, plus 2 with `word-break: break-all`, plus 4 with `keep-all`; 8 for characters nobody can see.
const { openBase, call, run, fs, path } = require('./browser.js');

// ASCII twice, because that's what most text consists of; the others stand for the classes of UAX #14. No Thai and the
// like: Chromium looks those languages up in a dictionary.
const ASCII = Array.from({ length: 94 }, (_, i) => String.fromCharCode(33 + i));
const OTHERS = [...'éßñ×÷°±§¡¿«»‘’“”‚„…–—‐‑†•€£¥₩%‰′″©®™→←∞≤αβбд', ...'אב', ...'あいぁっーアィ々〜、。，．（）「」『』【】！？：；・一二三漢字％￥', ...'가각힣', 'ᄀ', 'ᅡ', 'ᆨ',
  ...'😀👍❤☺⭐', '🏻', '🇩', '🇪', '\u200d', '\u0301', '\ufe0f', '\u00a0', '\u202f', '\u2060', '\u200b', '٠', '½', '²', '№', 'Ⅳ', '①'];

const measure = (texts) => {
  const out = texts.map(() => []);
  for (const mode of ['normal', 'break-all', 'keep-all']) {
    const holder = document.createElement('div');
    holder.style.cssText = `position:absolute;width:0;font:16px/20px Ahem;word-break:${mode}`;
    const lines = texts.map((t) => { const p = document.createElement('div'); p.textContent = t; holder.append(p); return p; });
    document.body.append(holder);
    lines.forEach((p, i) => {
      const range = document.createRange(), node = p.firstChild, top = p.getBoundingClientRect().top;
      let at = 0;
      out[i].push([...texts[i]].map((c) => {
        range.setStart(node, at);
        range.setEnd(node, at += c.length);
        const rects = [...range.getClientRects()].filter((r) => r.width > 0);
        return rects.length ? Math.floor((rects[0].top - top) / 20) : -1;
      }));
    });
    holder.remove();
  }
  return out;
};

run(async () => {
  const [count = 700, file = path.join(__dirname, '..', 'fixtures', 'breaks.json')] = process.argv.slice(process.argv.findIndex((a) => a.endsWith('breaks.js')) + 1);
  let state = 7;
  const random = () => (state = (state * 48271) % 2147483647) / 2147483647;
  const pick = (list) => list[Math.floor(random() * list.length)];
  const texts = Array.from({ length: +count }, (_, i) => {
    let s = '';
    for (let k = 0; k < 40; k++) s += random() < 0.07 && !s.endsWith(' ') && s ? ' ' : i % 2 || random() < 0.4 ? pick(ASCII) : pick(OTHERS);
    return s.trim();
  });
  const lines = await call(await openBase(), measure, texts);
  const out = texts.map((text, i) => {
    let at = '';
    const seen = [0, 0, 0];
    for (let k = 0; k < [...text].length; k++) {
      let digit = 0;
      if (lines[i].some((l) => l[k] < 0)) digit = 8;
      else lines[i].forEach((l, m) => { if (l[k] !== seen[m]) digit += 1 << m; seen[m] = l[k]; });
      at += digit;
    }
    return { text, at };
  });
  fs.writeFileSync(file, '[\n' + out.map((o) => JSON.stringify(o)).join(',\n') + '\n]\n');
  console.log(`${path.basename(file)}: ${out.length} strings, ${(fs.statSync(file).size / 1024).toFixed(0)} KB`);
});
