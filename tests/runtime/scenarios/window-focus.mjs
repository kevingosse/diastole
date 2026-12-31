// The window loses the keyboard and gets it back: what has the focus hears of it in the same order as in a browser.
import { App, sleep } from '../lib/app.mjs';

export const only = ['engine'];

const steps = [['click', 100, 35], ['leave'], ['return'], ['click', 300, 35], ['leave'], ['return'], ['click', 600, 300], ['leave'], ['return']];

export default async function (t) {
  const seen = {};
  await Promise.all(['web', 'engine'].map(async backend => {
    const app = new App(t.bin, '--data', t.path('data-' + backend), '--backend', backend, '--ui', t.package('window-focus'), '--paused');
    t.cleanup(() => app.kill());
    await app.ready();
    await app.poke('click', 1000, 500);  // on nothing, only to wake the browser up
    await sleep(300);
    const list = seen[backend] = [];
    let known = (await app.state()).log.length;
    for (const step of steps) {
      await app.poke(...step);
      await sleep(200);
      const { log } = await app.state();
      list.push(`${step[0]}: ${log.slice(known).join(', ')}`);
      known = log.length;
    }
  }));
  t.equal(seen.engine, seen.web, 'what the page heard');
  t.note(seen.engine.slice(0, 3).join(' | '));
}
