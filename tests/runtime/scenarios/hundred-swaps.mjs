// A hundred new UIs in a row, while the music plays and somebody keeps clicking.
import { sleep } from '../lib/app.mjs';

const kFilter = [170, 192], kNext = [103, 94];  // in the player UIs, CSS pixels

export default async function (t) {
  const app = await t.app();
  // Give the first UI a state of its own: text in the filter field.
  await app.poke('click', ...kFilter);
  await app.poke('type', 'o');
  await sleep(100);
  const first = await app.state();
  t.equal(first.filter, 'o', 'the filter');
  await app.ask('push', { path: t.package('two') });
  await app.ask('push', { path: t.package('three') });
  const start = (await app.ask('data')).data;

  // A UI that was replaced may still be ending, together with its browser processes.
  const memory = async enough => {
    const began = performance.now();
    let now;
    do { await sleep(1000); now = (await app.ask('perf', { ms: 500 })).memoryMB; } while (!enough(now) && performance.now() < began + 10000);
    return now;
  };

  const times = [];
  let clicks = 0, busy = true, last = Infinity, before;
  const clicking = (async () => {
    for (; busy; clicks++) {
      await app.poke('click', ...kNext);
      await sleep(100 + clicks * 37 % 230);  // at no particular moment of a swap
    }
  })();
  clicking.catch(() => {});  // it's awaited below, but not if the test fails before that
  for (let i = 0; i < 100; i++) {
    // The browser keeps things for later, but not any more for each new UI.
    if (i === 30) before = await memory(now => { const steady = last - now < 2; last = now; return steady; });
    const answer = await app.ask('push', { path: t.package(i % 2 ? 'three' : 'two') });
    if (!t.equal(answer.result, 'swapped', `swap ${i}`) || !t.check(!answer.stateReset, `swap ${i} kept the state`)) break;
    times.push(answer.ms);
    const state = await app.state();
    // The number counts UIs since the start: it starts over if the state is lost once.
    if (!t.equal(state.generation, i + 4, 'the generation') || !t.equal(state.filter, 'o', 'the filter')) break;
  }
  busy = false;
  await clicking;
  await sleep(100);

  const [state, { data }] = [await app.state(), await app.ask('data')];
  t.check(Math.abs(state.seen.positionSec - data.positionSec) < 0.3, `the time in the UI (${state.seen.positionSec}) follows the app (${data.positionSec})`);
  t.equal({ ...state.seen, positionSec: 0 }, { ...data, positionSec: 0 }, "the UI's copy of the data");
  // Every click has reached the app: first the queue is played, then the library goes on.
  const order = [...start.queue], at = (Number((order.at(-1) ?? start.currentId).slice(1)) + clicks - order.length) % 24;
  t.equal(data.currentId, clicks > order.length ? 't' + (at || 24) : order[clicks - 1], `the song after ${clicks} clicks`);
  t.check(app.exitCode === undefined, 'the app never restarted');

  const most = before + (t.backend === 'engine' ? 5 : 25), after = await memory(now => now < most);
  times.sort((a, b) => a - b);
  t.note(`100 swaps: median ${Math.round(times[50])} ms, p95 ${Math.round(times[94])} ms, slowest ${Math.round(times[99])} ms. ${clicks} clicks in between.`);
  t.note(`memory of all processes: ${before} MB after 30 swaps, ${after} MB after 100 (each with one sleeping UI)`);
  if (!t.checked) t.check(after < most, 'memory stays about the same');
  t.equal(app.events.filter(e => /^(rejected|rolled back|error)/.test(e)), [], 'trouble');
}
