// Blurs and shadows of filters in something that cuts off its content look the same in the engine and in a browser.
import { App, sleep } from '../lib/app.mjs';
import { blocks, difference } from '../lib/pictures.mjs';

export const only = ['engine'];
const cells = ['shadow in a round box', 'blur in a round box', 'shadow in a turned round box', 'shadow in a square box', 'blur in a square box', 'colours in a round box',
  'shadow in a circle', 'blur in a polygon', 'shadow, cut to a circle itself', 'blur, cut by itself', 'masked shadow', 'masked shadow in a round box',
  'scrolled shadows', 'shadow of a blur in a round box', 'blur of a cut shadow in a round box', 'shadows in a faded round box', 'shadow in a blended round box', 'glass with a shadow in a round box',
  'shadow in depth in a round box', 'shadow in depth, cut by itself', 'mask and blend mode in depth', 'shadow in a round box in depth', 'shadow of a word', 'slider in a round box',
  'shadow in a clipped group in SVG', 'clipped shadow in SVG', 'clipped, faded group in SVG', 'SVG in a round box', 'shadow in a clip in a canvas', 'light in a clip in a canvas',
  'shadow at the left edge of the window', 'round, turned canvas', 'canvas in a round box', 'faded shadow and blur', 'blur in a larger round box', 'shadow in a turned square box',
  'blur in a masked group in SVG', 'faded group in SVG', 'blended blur in SVG', 'blur at the lower edge of the window', 'shadow of a masked shadow in a round box', 'shadow of what is cut off'];

export default async function (t) {
  const [web, engine] = await Promise.all(['web', 'engine'].map(async backend => {
    const app = new App(t.bin, '--data', t.path('data-' + backend), '--backend', backend, '--ui', t.package('cut'), '--paused'), path = t.path(backend + '.png');
    t.cleanup(() => app.kill());
    const { scale } = await app.ready();
    await sleep(500);
    await app.ask('capture', { path });
    return cells.map((_, i) => blocks(path, [i % 6 * 190, Math.floor(i / 6) * 114, 190, 114].map(v => Math.round(v * scale))));
  }));
  cells.forEach((cell, i) => {
    const { most, at } = difference(web[i], engine[i]);
    if (process.env.ALL) t.note(`${cell}: ${most.toFixed(1)} at ${at}`);
    t.check(most < 15, `${cell}: ${most.toFixed(1)} of 255 apart at ${at}`);
  });
}
