// The user closes the app at a bad moment. It has to go at once, and in good order.
import { sleep } from '../lib/app.mjs';

export default async function (t) {
  const times = [];
  for (const [when, prepare] of [
    ['with a stuck UI', async app => { await app.ask('push', { path: t.package('loops-on-click') }); await sleep(200); await app.poke('click', 90, 55); await sleep(300); }],
    ['in the middle of a swap', async app => { app.pipe.send({ op: 'push', path: t.package('two') }); await sleep(30); }],
    ['while a new UI is stuck', async app => { app.pipe.send({ op: 'push', path: t.package('loops-on-mount') }); await sleep(800); }],
    ['right at the start', null],
  ]) {
    const app = await t.app();
    await prepare?.(app);
    const began = performance.now();
    t.equal(await app.close(), 0, `the exit code ${when}`);
    times.push(`${Math.round(performance.now() - began)} ms ${when}`);
  }
  t.note(`closed after ${times.join(', ')}`);
}
