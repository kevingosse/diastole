// Lines under, through and over text look the same in the engine and in a browser, and so does text that shows its background.
import { App, sleep } from '../lib/app.mjs';
import { blocks, difference } from '../lib/pictures.mjs';

export const only = ['engine'];
const cells = [...['solid', 'dashed', 'dotted', 'double', 'wavy'].flatMap(style => ['small underline', 'underline', 'thick underline', 'line-through', 'overline', 'larger underline', 'turned underline'].map(what => `${style} ${what}`)),
  'far away', 'close, with wide letters', 'serif', 'through the letters', 'link and other inline elements', 'with a shadow', 'two lines of small text',
  'transparent', 'three at once', 'below another colour', 'below another size', 'with an outline', 'gradient in text',
  'gradient in turned text', 'gradient in text with round corners', 'shadow over a gradient in text', 'shadow of a wave', 'shadow of dashes', 'blurred shadow of a line', 'slashes and Chinese'];

export default async function (t) {
  const [web, engine] = await Promise.all(['web', 'engine'].map(async backend => {
    const app = new App(t.bin, '--data', t.path('data-' + backend), '--backend', backend, '--ui', t.package('lines'), '--paused'), path = t.path(backend + '.png');
    t.cleanup(() => app.kill());
    const { scale } = await app.ready();
    await sleep(500);
    await app.ask('capture', { path });
    return cells.map((_, i) => blocks(path, [i % 7 * 170, Math.floor(i / 7) * 98, 170, 98].map(v => Math.round(v * scale))));
  }));
  cells.forEach((cell, i) => {
    const { most, at } = difference(web[i], engine[i]);
    if (process.env.ALL) t.note(`${cell}: ${most.toFixed(1)} at ${at}`);
    t.check(most < 40, `${cell}: ${most.toFixed(1)} of 255 apart at ${at}`);
  });
}
