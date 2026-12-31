// SVG looks the same in the engine and in a browser.
import { App, sleep } from '../lib/app.mjs';
import { blocks, difference } from '../lib/pictures.mjs';

export const only = ['engine'];

export default async function (t) {
  const [web, engine] = await Promise.all(['web', 'engine'].map(async backend => {
    const app = new App(t.bin, '--data', t.path('data-' + backend), '--backend', backend, '--ui', t.package('shapes'), '--paused'), path = t.path(backend + '.png');
    t.cleanup(() => app.kill());
    await app.ready();
    await sleep(500);
    await app.ask('capture', { path });
    return blocks(path);
  }));
  const { most, at } = difference(web, engine);
  t.note(`at most ${most.toFixed(1)} of 255 apart, at ${at}`);
  t.check(most < 60, 'both pictures show the same');  // dashes may end 2.5 of 8 pixels off: browsers measure curves roughly
}
