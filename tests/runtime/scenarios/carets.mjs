// Where the caret of a text field is: the engine must keep it, move it and tell the script about it like a browser.
import { App, sleep } from '../lib/app.mjs';

export const only = ['engine'];

const button = i => ['click', 70, 215 + 40 * i], press = (...keys) => keys.map(key => ['press', key]);
const [insert, lineFocus, lineSelect, areaRange, areaFocus, value, tooFar] = Array.from({ length: 7 }, (_, i) => button(i));
const steps = [
  press('Tab'),                               // one line: everything is selected
  press('Left', 'Right', 'Right', 'Right'),
  press('Tab'),                               // several lines: the caret is where it was, at first at the end
  press('Up', 'Home', 'Right', 'Right'),
  [['click', 40, 78]],                        // into the middle of the text
  [insert, ...press('x')],
  [lineFocus, ...press('y')],                 // where it was before
  [lineSelect, ...press('z')],
  [areaRange],                                // while something else has the focus
  [areaFocus, ...press('w')],
  [value],
  [lineFocus, ...press('v')],                 // a new value puts it at the end
  [tooFar, areaFocus, ...press('u')],
  press('Tab'),                               // the text between the tags: at the start
  press('t', 'Right'),
  press('Tab', '3'),                          // a number has no caret that a script could ask for
];

export default async function (t) {
  const apps = await Promise.all(['web', 'engine'].map(async backend => {
    const app = new App(t.bin, '--data', t.path('data-' + backend), '--backend', backend, '--ui', t.package('carets'), '--paused');
    t.cleanup(() => app.kill());
    await app.ready();
    await app.poke('click', 700, 500);  // on nothing, only to wake the browser up
    await sleep(200);
    return app;
  }));
  const both = what => Promise.all(apps.map(what)), same = ([web, engine]) => JSON.stringify(web) === JSON.stringify(engine);
  let states;
  for (const [i, step] of steps.entries()) {
    for (const poke of step) await both(async app => { await app.poke(...poke); await app.settle(); });
    states = await both(app => app.state());
    // On a busy PC the browser may need longer.
    for (const end = performance.now() + 5000; !same(states) && performance.now() < end;) { await sleep(50); states = await both(app => app.state()); }
    if (!t.equal(states[1], states[0], `step ${i}, ${step.map(poke => poke.slice(1)).join(' ')}`) && !process.env.ALL) return;
  }
  t.equal(...apps.map(app => app.events.filter(e => /^(rejected|error|rolled)/.test(e))).reverse(), 'errors');
  const { log, ...last } = states[0];
  if (process.env.ALL) for (const line of log) t.note(line);
  t.note(`${steps.length} steps, ${log.length} notes, at the end ${JSON.stringify(last)}`);
}
