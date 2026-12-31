// Shadows and blurs in elements that are turned, scaled or mirrored look the same in the engine and in a browser.
import { App, sleep } from '../lib/app.mjs';
import { blocks, cells, difference } from '../lib/pictures.mjs';

export const only = ['engine'];
const names = ['turned 90', 'turned 215', 'mirrored', 'larger', 'smaller', 'turned parent', 'larger blur', 'smaller blur', 'turned blur in a larger parent', 'glass', 'larger glass', 'smaller glass',
  'masked', 'blur and shadow', 'turned canvas', 'larger canvas', 'turned group in SVG', 'turned SVG', 'turned box-shadow', 'larger box-shadow', 'turned text-shadow', 'larger text-shadow', 'in depth', 'turned slider'];

export default async function (t) {
  let scale;
  const [web, engine] = await Promise.all(['web', 'engine'].map(async backend => {
    const app = new App(t.bin, '--data', t.path('data-' + backend), '--backend', backend, '--ui', t.package('turned'), '--paused'), path = t.path(backend + '.png');
    t.cleanup(() => app.kill());
    ({ scale } = await app.ready());
    await sleep(500);
    await app.ask('capture', { path });
    return blocks(path, cells(names.length, 6, 190, 190, scale));
  }));
  // Below 150 %, browsers draw letters with coloured edges. And with a scale in between, glass can begin in the middle of a pixel.
  const allowed = cell => scale < 1.5 && cell.endsWith('text-shadow') ? 32 : scale % 1 ? 18 : 15;
  names.forEach((cell, i) => {
    const { most, at } = difference(web[i], engine[i]);
    if (process.env.ALL) t.note(`${cell}: ${most.toFixed(1)} at ${at}`);
    t.check(most < allowed(cell), `${cell}: ${most.toFixed(1)} of 255 apart at ${at}`);
  });
}
