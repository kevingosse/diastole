// All kinds of fields, used with the keyboard alone: the engine must do what the browser does.
import { App, sleep } from '../lib/app.mjs';

export const only = ['engine'];

// What is pressed, one step after the other. Tab goes to the next field.
const steps = [
  ['Tab'], ['Home'], ['1'], ['Down'], ['2'], ['Up'], ['3'], ['End'], ['4'],  // one line of text
  ['Tab'],                                             // to the first select
  ['Down'], ['Down'], ['Home'], ['End'], ['Up'],       // Copenhagen can't be chosen
  ['d'], ['d'], ['wait'], ['e', 's'], ['wait'],        // by their first letters: Dresden, then Dortmund. "es" is Essen
  ['Tab'], ['Down'], ['Down'],                         // values that are objects
  ['Tab'], ['Down'], ['Down'], ['Down'], ['Up'],       // groups, one of them disabled, and a null
  ['Tab'], ['Down'],                                   // nothing chosen by the script
  ['Tab'], ['Down'],                                   // no binding
  ['Tab'],
  ['Tab'], ['Space'], ['Space'],                       // the disabled one is left out. A half-checked box
  ['Tab'], ['Space'],                                  // adds an option to the last but one select, which waits for it
  ['Tab'], ['Down'],                                   // radio buttons
  ['Tab'], ['Right'], ['Right'], ['Home'], ['PageUp'], // slider
  ['Tab'], ['End'], ['x'],
  ['Tab'], ['End'], ['x'],                             // a text area that has its text between its tags
];

export default async function (t) {
  const apps = await Promise.all(['web', 'engine'].map(async backend => {
    const app = new App(t.bin, '--data', t.path('data-' + backend), '--backend', backend, '--ui', t.package('fields'), '--paused');
    t.cleanup(() => app.kill());
    await app.ready();
    await app.poke('click', 1000, 500);  // on nothing, only to wake the browser up
    await sleep(200);
    return app;
  }));
  const both = what => Promise.all(apps.map(what)), same = ([web, engine]) => JSON.stringify(web) === JSON.stringify(engine);
  let states, late = 0;
  for (const [i, step] of steps.entries()) {
    if (step[0] === 'wait') { await sleep(1300); continue; }
    await both(async app => { for (const key of step) await app.poke('press', key); await app.settle(); });
    states = await both(app => app.state());
    // On a busy PC the browser may need longer.
    for (const end = performance.now() + 5000; !same(states) && performance.now() < end; late++) { await sleep(50); states = await both(app => app.state()); }
    if (!t.equal(states[1], states[0], `step ${i}, ${step.join(' ')}`)) return;
  }
  t.equal(...apps.map(app => app.events.filter(e => /^(rejected|error|rolled)/.test(e))).reverse(), 'errors');
  const { log, ...last } = states[0];
  t.note(`${steps.length} steps${late ? `, ${late} times one of them was late` : ''}, at the end ${JSON.stringify(last)}`);
}
