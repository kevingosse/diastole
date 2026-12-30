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
];

export default async function (t) {
  const seen = {};
  await Promise.all(['web', 'engine'].map(async backend => {
    const app = new App(t.bin, '--data', t.path('data-' + backend), '--backend', backend, '--ui', t.package('fields'), '--paused');
    t.cleanup(() => app.kill());
    await app.ready();
    await app.poke('click', 1000, 500);  // on nothing, only to wake the browser up
    await sleep(200);
    const list = seen[backend] = [];
    for (const step of steps) {
      if (step[0] === 'wait') { await sleep(1300); continue; }
      for (const key of step) await app.poke('press', key);
      await sleep(150);
      list.push({ after: step.join(' '), ...await app.state() });
    }
    list.push({ errors: app.events.filter(e => /^(rejected|error|rolled)/.test(e)) });
  }));
  for (let i = 0; i < seen.web.length; i++) if (!t.equal(seen.engine[i], seen.web[i], `step ${i}, ${seen.web[i].after}`)) break;
  const { log, ...last } = seen.web.at(-2);
  t.note(`${steps.length} steps, at the end ${JSON.stringify(last)}`);
}
