// Disabled groups, inert parts, buttons that switch themselves off, and passwords: the engine must do what the browser does.
import { App, sleep } from '../lib/app.mjs';

export const only = ['engine'];

const SWITCH = [20, 20], INSIDE = [140, 25], TEXT = [340, 25], STACK = [100, 125], SWAP = [40, 175], SECRET = [240, 175], SHOW = [300, 175], LAST = [40, 215];
const steps = [
  INSIDE, TEXT, 'x',                                   // disabled together with their group
  SWITCH, INSIDE, 'Space', TEXT, 'x',                  // its legend can still be used
  INSIDE, SWITCH, INSIDE, 'x',
  STACK, SWAP, STACK, SWAP, STACK,                     // through what is inert
  SECRET, 'End', 'a', 'Home', 'b', 'Right', 'c',
  SHOW, SECRET, 'End', 'd',
  LAST, 'Space', 'x', LAST,
  SWITCH, 'Tab', 'Tab', 'y', 'Tab', 'Space', 'Tab', 'Space', // only what can be used gets the focus
];

export default async function (t) {
  const seen = {};
  await Promise.all(['web', 'engine'].map(async backend => {
    const app = new App(t.bin, '--data', t.path('data-' + backend), '--backend', backend, '--ui', t.package('reach'), '--paused');
    t.cleanup(() => app.kill());
    await app.ready();
    await app.poke('click', 1000, 500);  // on nothing, only to wake the browser up
    await sleep(200);
    const list = seen[backend] = [];
    for (const step of steps) {
      if (typeof step === 'string') await app.poke('press', step); else await app.poke('click', ...step);
      await app.settle();
      list.push({ after: `${step}`, ...await app.state() });
    }
    list.push({ errors: app.events.filter(e => /^(rejected|error|rolled)/.test(e)) });
  }));
  for (let i = 0; i < seen.web.length; i++) if (!t.equal(seen.engine[i], seen.web[i], `step ${i + 1}, ${seen.web[i].after}`)) break;
  t.note(`${steps.length} steps, at the end ${JSON.stringify(seen.engine.at(-2))}`);
}
