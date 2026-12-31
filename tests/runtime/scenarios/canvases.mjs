// Canvases in unusual situations: the engine must draw what the browser draws, and measure the same texts.
import { App, sleep } from '../lib/app.mjs';
import { blocks, difference } from '../lib/pictures.mjs';

export const only = ['engine'];

export default async function (t) {
  const seen = {};
  await Promise.all(['web', 'engine'].map(async backend => {
    const app = new App(t.bin, '--data', t.path('data-' + backend), '--backend', backend, '--ui', t.package('canvases'), '--paused');
    t.cleanup(() => app.kill());
    await app.ready();
    const click = (x, y) => app.poke('click', x, y);
    const picture = async name => { const path = t.path(`${name}-${backend}.png`); await app.ask('capture', { path }); return blocks(path); };
    await sleep(500);
    const pictures = [await picture('first')];
    await click(50, 275);
    await sleep(500);
    pictures.push(await picture('wide'));
    await click(50, 405);   // how often the resting canvas was drawn: at the start and after its size changed
    await click(50, 555);
    await sleep(1000);
    const { painted, sizes } = await app.state();
    seen[backend] = { pictures, painted, sizes, trouble: app.events.filter(e => /^(rejected|error|rolled)/.test(e)) };
  }));
  const { web, engine } = seen;
  web.pictures.forEach((picture, i) => {
    const { most, at } = difference(picture, engine.pictures[i]);
    t.note(`${['first', 'after its size changed'][i]}: at most ${most.toFixed(1)} of 255 apart, at ${at}`);
    t.check(most < 40, 'both pictures show the same');
  });
  t.equal([web.painted, engine.painted], [2, 2], 'how often the resting canvas was drawn');
  // The browser rounds the edges of letters to whole pixels. It draws letters above 256 px from ones that are 64 px high, so
  // there it's 300 / 64 pixels.
  t.equal([web.sizes.length, engine.sizes.length], [52, 52], 'how many letters were measured');
  const off = web.sizes.flatMap(([letter, ...numbers], i) => numbers.map((v, k) => ({ letter, web: v, engine: engine.sizes[i][k + 1], limit: !k ? 0.5 : i < 39 ? 1.5 : 5 }))).filter(x => !(Math.abs(x.web - x.engine) <= x.limit));
  t.equal(off, [], 'letters with another size');
  t.equal([web.trouble, engine.trouble], [[], []], 'trouble');
}
