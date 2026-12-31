// A picture made of many large shapes: none of them may be missing in the engine, also after another UI and when it's shown again.
import { App, sleep } from '../lib/app.mjs';
import { blocks, difference } from '../lib/pictures.mjs';

export const only = ['engine'];

export default async function (t) {
  const [web, engine] = await Promise.all(['web', 'engine'].map(async backend => {
    const app = new App(t.bin, '--data', t.path('data-' + backend), '--backend', backend, '--ui', t.package('landscape'), '--paused'), pictures = [];
    t.cleanup(() => app.kill());
    await app.ready();
    for (const name of ['first', 'second']) {
      if (name === 'second') for (const ui of ['shapes', 'landscape']) await app.ask('push', { path: t.package(ui) });
      await sleep(500);
      const path = t.path(`${name}-${backend}.png`);
      await app.ask('capture', { path });
      pictures.push(await blocks(path));
    }
    const { log } = await app.ask('log');
    t.equal(log.filter(l => l.l === 'warn' || l.l === 'error'), [], `trouble in the ${backend} view`);
    return pictures;
  }));
  web.forEach((picture, i) => {
    const { most, at } = difference(picture, engine[i]);
    t.note(`at most ${most.toFixed(1)} of 255 apart, at ${at}`);
    t.check(most < 40, 'both pictures show the same');
  });
}
