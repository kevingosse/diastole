// Plays a package in the engine with random input and compares every partial repaint with a complete one, see native/repaint_test.cpp.
import { execFile } from 'node:child_process';
import fs from 'node:fs';
import path from 'node:path';
import { readPackage } from '../../../kit/src/compile/package.mjs';
import { program } from './system.mjs';

// Messages that change something: every value of the data the other way round, and back.
export function changesOf(data) {
  const set = (p, v) => JSON.stringify({ t: 'set', p, v }), lines = [];
  for (const [name, v] of Object.entries(data)) {
    if (typeof v === 'boolean') lines.push(set(name, !v), set(name, v));
    else if (typeof v === 'number') lines.push(set(name, v * 0.5), set(name, v * 0.9), set(name, v));
    else if (Array.isArray(v) && v.length > 1) lines.push(set(name, v.toReversed()), set(name, v.slice(1)), set(name, v), JSON.stringify({ t: 'splice', p: name, i: 0, n: 1, v: [] }), set(name, v));
  }
  return lines;
}

// `folder`: for the unpacked package. Resolves to { ok, text }.
export function repaint(bin, dia, folder, data, { frames = 600, seed = 1, args = [] } = {}) {
  const unpacked = path.join(folder, 'package');
  if (!fs.existsSync(unpacked)) for (const [name, bytes] of readPackage(fs.readFileSync(dia)).files) {
    const file = path.join(unpacked, name);
    fs.mkdirSync(path.dirname(file), { recursive: true });
    fs.writeFileSync(file, bytes);
  }
  const at = name => path.join(folder, name);
  fs.writeFileSync(at('data.json'), JSON.stringify(data));
  fs.writeFileSync(at('changes.txt'), changesOf(data).join('\n'));
  return new Promise(done => execFile(program(bin, 'dia-repaint'), [unpacked, at('data.json'), at('changes.txt'), frames, seed, ...args], { maxBuffer: 1 << 24 }, (error, text, errors) => done({ ok: !error, text: text + errors })));
}
