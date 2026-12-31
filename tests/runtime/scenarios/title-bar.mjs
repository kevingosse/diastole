// A page that brings its own title bar: a double click there makes the window fill the screen, and the next one undoes it.
// WebView2 sees to that by itself, and only listens to a real mouse. In our engine and in WebKit it's our work.
import { sleep, until } from '../lib/app.mjs';
import { windows } from '../lib/system.mjs';

export const only = windows ? ['engine'] : ['kit'];

export default async function (t) {
  const app = await t.app();
  await app.ask('push', { path: t.package('title-bar') });
  const shape = async wanted => {
    let now;
    await until(async () => (now = await app.poke('shape')) === wanted, 5000, () => `a ${wanted} window, it's ${now}`);
  };
  await shape('normal');
  await app.poke('double', 200, 30);
  await shape('maximized');
  await app.poke('double', 200, 30);
  await shape('normal');
  // Not on what isn't part of the drag region.
  await sleep(500);  // until the page has its old size back
  const [width] = (await app.ask('info')).size;
  await app.poke('double', width - 50, 30);
  await until(async () => (await app.state()).doubles === 1, 5000, 'the double click on the button');
  t.equal([(await app.state()).clicks, await app.poke('shape')], [2, 'normal'], 'after a double click on a button in it');
  t.equal(app.events.filter(e => /^(rejected|rolled back|error)/.test(e)), [], 'trouble');
}
