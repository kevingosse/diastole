// When only a part of the window is painted again, it looks as if all of it had been. Off screen, so it doesn't matter whether
// the monitors are awake.
import fs from 'node:fs';
import path from 'node:path';
import { repaint } from '../lib/repaint.mjs';

export const only = ['engine'];
const data = JSON.parse(fs.readFileSync(path.join(import.meta.dirname, '../../../demo/player/app.data.json'), 'utf8'));

export default async function (t) {
  const tries = [['repaints', 1, 1200], ['repaints', 1.5, 600], ['player', 1.25, 400]];
  const results = await Promise.all(tries.map(async ([ui, scale, frames], i) => {
    const folder = t.path(String(i));
    fs.mkdirSync(folder);
    return { ui, scale, ...await repaint(t.bin, t.package(ui), folder, data, { frames, args: ['--scale', scale, '--stream', 'spectrum:48'] }) };
  }));
  for (const { ui, scale, ok, text } of results) {
    t.check(ok, `${ui} at scale ${scale}:\n${text}`);
    if (ok) t.note(`${ui} at scale ${scale}: ${text.trim().split('\n').at(-1)}`);
  }
}
