// A package without a variant for the engine is drawn by a web view. What the user was doing moves along, there and back.
import { sleep } from '../lib/app.mjs';

export const only = ['engine'];

export default async function (t) {
  const app = await t.app(), times = { engine: [], web: [] };
  await app.poke('click', 170, 192);
  await app.poke('type', 'o');
  await sleep(100);
  const before = await app.ask('perf', { ms: 1000 });
  for (let i = 0; i < 10; i++) {
    const kind = i % 2 ? 'engine' : 'web', answer = await app.ask('push', { path: t.package(i % 2 ? 'two' : 'three-web') });
    if (!t.equal([answer.result, answer.stateReset], ['swapped', false], `swap ${i}`)) return;
    times[kind].push(Math.round(answer.ms));
    const { filter, generation } = await app.state();
    t.equal([(await app.ask('info')).backend, filter, generation], [kind, 'o', i + 2], `after swap ${i}`);
  }
  const back = await app.ask('rollback');
  t.equal([back.ok, (await app.ask('info')).backend], [true, 'web'], 'the way back');
  await app.ask('push', { path: t.package('two') });
  const after = await app.ask('perf', { ms: 1000 });
  t.note(`to a web view: ${times.web.join(', ')} ms. Back to the engine: ${times.engine.join(', ')} ms`);
  t.note(`memory: ${before.memoryMB} MB with the engine alone, ${after.memoryMB} MB with a web view asleep`);
  t.equal(app.events.filter(e => /^(rejected|error)/.test(e)), [], 'trouble');
}
