// Fields that change what is typed into them. Some of their handlers are slower than the user: then the next letter has to
// wait for them, like in a browser, or it gets lost. And fields for numbers take what could become a number.
import { App, sleep, until } from '../lib/app.mjs';

export const only = ['engine'];

const keys = ['Left', 'Right', 'Home', 'End', 'Backspace', 'Delete', 'Up', 'Down'];

// 60 times some letters and then a key. The same every time, unless SEED says otherwise. With some seeds, a number beyond 1e18
// comes up. After an arrow key, Chromium writes it in another way than the engine: that's no error.
function* anything() {
  let seed = Number(process.env.SEED ?? 7);
  const next = below => (seed = seed * 48271 % 2147483647) % below;
  for (let i = 0; i < 60; i++) {
    yield ['type', Array.from({ length: 1 + next(4) }, () => '0123456789012345678..e--+,x'[next(27)]).join('')];
    yield ['press', keys[next(keys.length)]];
  }
}
const letters = text => [...text].map(letter => ['type', letter]);
const steps = [
  [0, ['press', 'Left'], ...letters('abcdefghijklmnop')], [1, ...letters('the quick brown fox')], [2, ...letters('only five')],
  [3, ...letters('a1b2c'), ['press', 'Home'], ...letters('9z8')],
  [4, ['press', 'Home'], ['press', 'Right'], ...letters('xyz')],
  [5, ...anything()],
  [6, ['press', 'Down'], ['press', 'Up'], ['press', 'Up'], ['type', '.7'], ['press', 'Down'], ['type', '9'], ['press', 'Up'], ['press', 'Down'], ['press', 'Down']],
  [0],
];

export default async function (t) {
  const states = await Promise.all(['web', 'engine'].map(async backend => {
    const app = new App(t.bin, '--data', t.path('data-' + backend), '--backend', backend, '--ui', t.package('typing'), '--paused');
    t.cleanup(() => app.kill());
    await app.ready();
    await app.poke('click', 700, 500);  // on nothing, only to wake the browser up
    await sleep(200);
    for (const [field, ...what] of steps) {
      await app.poke('click', 280, 25 + 40 * field);
      await app.settle();
      for (const [kind, arg] of what) {
        await app.poke(kind, arg);
        // The browser takes letters that are already waiting for a part of the key. No keyboard is that fast. Once the UI
        // has answered, the key is through.
        if (kind === 'press') { await sleep(30); await app.state(); }
        // Its very first key can take much longer.
        if (kind === 'press' && field === 0) await until(async () => (await app.state()).keys === 1, 10000, 'the first key');
      }
      await sleep(field < 3 ? 80 * what.length : 200);
    }
    return app.state();
  }));
  const [web, engine] = states.map(({ log, ...state }) => state), [heard, reported] = states.map(state => state.log);
  const first = heard.findIndex((line, i) => line !== reported[i]);
  if (first >= 0) t.equal(reported.slice(Math.max(first - 3, 0), first + 3), heard.slice(Math.max(first - 3, 0), first + 3), `event ${first} of ${heard.length}`);
  t.equal(reported.length, heard.length, 'the number of events');
  t.equal(engine, web, 'what the fields have become');
  t.equal([engine.text, engine.upper, engine.short], ['abcdefghijklmnop', 'THE QUICK BROWN FOX', 'only '], 'no letter is lost');
  t.note(`${heard.length} events, at the end ${JSON.stringify(web)}`);
}
