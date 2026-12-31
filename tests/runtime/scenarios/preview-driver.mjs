// diastole-preview: what the kit asks for, and UIs that don't work.
import fs from 'node:fs';
import { decode } from '../../../kit/src/preview/png.mjs';
import { startPreview } from '../lib/preview.mjs';

const track = n => ({ id: 't' + n, title: 'Track ' + n, artist: 'Artist', album: 'A', year: 2024, genre: 'x', durationSec: 200, hue: 0, liked: false, plays: 0 });
const data = { tracks: Array.from({ length: 24 }, (_, i) => track(i + 1)), queue: [], currentId: 't3', playing: true, positionSec: 87.4, volume: 0.7 };

export const only = ['web'];

export default async function (t) {
  const { ask, value, click, key, end } = startPreview(t);
  const ui = { package: t.package('two'), size: [1000, 700], scale: 1, data, state: null, streams: { spectrum: Array(48).fill(0.5) } };
  const opened = await ask('open', { ...ui, init: 'window.early = document.body === null' });
  t.check(opened.ok && opened.marks > 10 && opened.log.length === 0, `open: ${JSON.stringify(opened)}`);
  t.equal(await value('[innerWidth, innerHeight, devicePixelRatio, document.visibilityState, document.hasFocus(), window.early]'), [1000, 700, 1, 'visible', true, true], 'the page');
  t.equal(await value('dia.streams.spectrum[47]'), 0.5, 'streams');
  t.match(await value('nope.x'), /ReferenceError: (nope is not defined|Can't find variable: nope)/, 'an error in eval');
  await click('#filter');
  await ask('text', { text: 'Track 1' });
  await key('2');
  t.equal(await value('[document.activeElement.id, filter.value, document.querySelectorAll("li").length]'), ['filter', 'Track 12', 1], 'typing');
  await key('a', [process.platform === 'darwin' ? 'meta' : 'ctrl']);
  await key('Backspace');
  t.equal(await value('[filter.value, document.querySelectorAll("li").length]'), ['', 24], 'keys');
  await click('#next');
  t.equal((await ask('calls')).calls, [{ m: 'next', a: [] }], 'calls');
  t.equal((await ask('calls')).calls, [], 'calls since then');
  const file = t.path('preview.png');
  t.check((await ask('capture', { path: file, clip: [0, 0, 300, 200] })).ok, 'capture');
  t.equal([fs.readFileSync(file).readUInt32BE(16), fs.readFileSync(file).readUInt32BE(20)], [300, 200], 'the picture');
  await ask('open', { ...ui, size: [600, 400], scale: 2, state: { generation: 7, filter: '1', scroll: 0 } });
  t.equal(await value('[innerWidth, devicePixelRatio, filter.value, generation]'), [600, 2, '1', 8], 'another size, with a state');

  // Whatever the screen has, a picture gets the pixels that were asked for: a line one pixel wide is black in one column only.
  // GTK knows whole scales only, and makes the others from a larger picture.
  for (const scale of process.platform === 'linux' ? [1, 2, 3] : [1, 1.25, 2, 3]) {
    await ask('open', { ...ui, size: [400, 300], scale });
    t.equal(await value(`[devicePixelRatio, matchMedia('(resolution: ${scale}dppx)').matches]`), [scale, true], 'the scale');
    const box = (left, width, color) => `<div style="position: fixed; z-index: 9; top: 0; height: 100%; left: ${left}px; width: ${width}px; background: ${color}"></div>`;
    await value(`document.body.insertAdjacentHTML('beforeend', ${JSON.stringify(box(0, 400, '#fff') + box(40 / scale, 1 / scale, '#000'))})`);
    await ask('capture', { path: file });
    const { width, height, data } = decode(fs.readFileSync(file)), row = [38, 39, 40, 41, 42].map(x => data[(20 * width + x) * 4]);
    t.equal([width, height, row.map(v => v < 40 ? 'black' : v > 215 ? 'white' : v)], [400 * scale, 300 * scale, ['white', 'white', 'black', 'white', 'white']], `a picture at scale ${scale}`);
  }

  // The same for UIs that don't work: a reason, and the driver goes on. Another preview doesn't notice.
  const other = startPreview(t);
  await other.ask('open', ui);
  t.match((await ask('open', { package: t.package('throws-on-load') })).error, /script failed while loading: .*title/, 'throws-on-load');
  t.match((await ask('open', { package: t.package('loops-on-mount') })).error, /not mounted within 3 s/, 'loops-on-mount');
  t.match((await ask('open', { package: t.package('logs-forever') })).error, /flooded the app with messages/, 'logs-forever');
  t.match((await ask('open', { package: t.package('requests-forever') })).error, /requested files in an endless loop/, 'requests-forever');
  t.equal(await other.value('6 * 7'), 42, 'another preview, while the browser of this one is blocked');
  const after = await ask('open', ui);  // the browser itself is blocked now
  t.check(after.ok, `open after requests-forever: ${after.error}`);
  t.equal(await other.value('6 * 7'), 42, 'another preview, after the browser of this one was ended');
  t.match((await ask('open', { package: t.path('nothing.dia') })).error, /can't read the package/, 'no package');
  t.equal((await ask('bogus')).error, "unknown op 'bogus'", 'unknown op');
  await ask('open', ui);
  t.match((await ask('eval', { js: 'for (;;);', timeout: 500 })).error, /no answer in time/, 'an endless loop');
  t.check((await ask('open', ui)).ok, 'open after an endless loop');
  await ask('close');
  t.equal((await ask('eval', { js: '1' })).error, 'no UI is open', 'after close');
  t.equal([await end(), await other.end()], [0, 0], 'the exit codes');
}
