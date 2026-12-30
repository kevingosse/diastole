// Writes ../break_classes.blood from the Unicode character database: node line_breaks.js DIR
// DIR holds LineBreak.txt, EastAsianWidth.txt, emoji-data.txt and DerivedGeneralCategory.txt of https://www.unicode.org/Public/17.0.0/ucd/
// (Chromium 156 has ICU 78, which is Unicode 17).
const fs = require('fs');
const path = require('path');
const dir = process.argv[2];
const read = (file, use) => {
  for (const line of fs.readFileSync(path.join(dir, file), 'utf8').split('\n')) {
    const m = line.match(/^([0-9A-F]+)(?:\.\.([0-9A-F]+))?\s*;\s*(\w+)/);
    if (m) for (let c = parseInt(m[1], 16), end = parseInt(m[2] ?? m[1], 16); c <= end; c++) use(c, m[3]);
  }
};
const lb = new Array(0x110000).fill('XX'), wide = new Uint8Array(0x110000), pictograph = new Uint8Array(0x110000), category = new Array(0x110000).fill('Cn');
// Unassigned characters in these blocks count as ideographs (see the head of LineBreak.txt), others as currency or letters.
for (const [a, b] of [[0x3400, 0x4dbf], [0x4e00, 0x9fff], [0xf900, 0xfaff], [0x1f000, 0x1faff], [0x1fc00, 0x1fffd], [0x20000, 0x2fffd], [0x30000, 0x3fffd]]) lb.fill('ID', a, b + 1);
lb.fill('PR', 0x20a0, 0x20d0);
read('LineBreak.txt', (c, v) => { lb[c] = v; });
read('EastAsianWidth.txt', (c, v) => { wide[c] = /^[FWH]$/.test(v) ? 1 : 0; });
read('emoji-data.txt', (c, v) => { if (v === 'Extended_Pictographic') pictograph[c] = 1; });
read('DerivedGeneralCategory.txt', (c, v) => { category[c] = v; });

const NAMES = ['AL', 'BK', 'SP', 'ZW', 'WJ', 'GL', 'CM', 'ZWJ', 'BA', 'HY', 'HH', 'BB', 'B2', 'CB', 'CL', 'CP', 'CP_WIDE', 'EX', 'IN', 'NS', 'OP', 'OP_WIDE',
  'QU', 'QU_OPEN', 'QU_CLOSE', 'IS', 'NU', 'PO', 'PR', 'SY', 'HL', 'ID', 'EB', 'EM', 'JL', 'JV', 'JT', 'H2', 'H3', 'RI', 'EB_LATER'];
const classOf = (c) => {
  const v = lb[c];
  if (v === 'AI' || v === 'SG' || v === 'XX' || v === 'AK' || v === 'AP' || v === 'AS') return pictograph[c] && category[c] === 'Cn' ? 'EB_LATER' : 'AL';
  if (v === 'VF' || v === 'VI') return 'CM';
  if (v === 'SA') return /^M[nc]$/.test(category[c]) ? 'CM' : 'AL';
  // Small kana may begin a line unless `line-break: strict` says otherwise.
  if (v === 'CJ') return 'ID';
  if (v === 'NL' || v === 'CR' || v === 'LF') return 'BK';
  if (v === 'OP' && wide[c]) return 'OP_WIDE';
  if (v === 'CP' && wide[c]) return 'CP_WIDE';
  if (v === 'QU') return category[c] === 'Pi' ? 'QU_OPEN' : category[c] === 'Pf' ? 'QU_CLOSE' : 'QU';
  if (v === 'ID' && pictograph[c] && category[c] === 'Cn') return 'EB_LATER';
  // Two kinds that alternate over 11,172 syllables; the lookup computes them.
  if (c >= 0xac00 && c <= 0xd7a3) return 'H2';
  if (!NAMES.includes(v)) throw new Error('unknown class ' + v);
  return v;
};
const runs = [];
for (let c = 0; c < 0x110000; c++) {
  const id = NAMES.indexOf(classOf(c));
  const kind = wide[c] * 64 + id;
  if (runs.length === 0 || runs.at(-1) % 128 !== kind) runs.push(c * 128 + kind);
}
const ascii = Array.from({ length: 128 }, (_, c) => NAMES.indexOf(classOf(c)));
const rows = (list, per) => { let s = ''; for (let i = 0; i < list.length; i += per) s += '    ' + list.slice(i, i + per).join(', ') + ',\n'; return s; };
fs.writeFileSync(path.join(__dirname, '..', 'break_classes.blood'), `namespace layout.breaks

// Written by reference/line_breaks.js from the Unicode Character Database 17.0.0 (© Unicode, Inc., see https://www.unicode.org/terms_of_use.html).

// Line breaking classes of UAX #14. Rare ones are folded into the class they mostly act like; opening and closing quotes,
// wide brackets and pictographs that aren't assigned yet have classes of their own, because rules ask for them.
${NAMES.map((n, i) => `const ${n}: u32 = ${i}`).join('\n')}

const ASCII_CLASSES: [u32; 128] = [
${rows(ascii, 32)}]

/// First character of each run of characters with the same class, times 128, plus 64 for wide characters, plus the class.
const CLASS_RUNS: [u32; ${runs.length}] = [
${rows(runs, 24)}]

const WIDE: u32 = 64

/// The class, plus WIDE for characters that East Asian fonts draw wide.
fn break_class(c: u32) -> u32 {
    if c < 128 { return ASCII_CLASSES[c.to_u64()] }
    if c >= 0xAC00 && c <= 0xD7A3 { return WIDE + if (c - 0xAC00) % 28 == 0 { H2 } else { H3 } }
    let low: u64 = 0
    let high = CLASS_RUNS.len
    while high - low > 1 {
        let middle = (low + high) / 2
        if CLASS_RUNS[middle] / 128 <= c { low = middle } else { high = middle }
    }
    CLASS_RUNS[low] % 128
}
`);
console.log(runs.length, 'runs');
