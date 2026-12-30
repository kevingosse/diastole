// Clicks belong to the UI they were made in. If that one is so busy that a new UI takes its place before it got to them,
// they still count: once, and at once.
import { sleep, until } from '../lib/app.mjs';

const kClicks = 10, number = id => Number(id.slice(1));

export default async function (t) {
  const app = await t.app(), song = async () => number((await app.ask('data')).data.currentId);
  await app.ask('push', { path: t.package('slow-clicks') });
  const { queue } = (await app.ask('data')).data;
  for (let i = 0; i < queue.length; i++) { await app.poke('click', 100, 100); await sleep(200); }  // from here on, songs come in order
  const before = await song();

  for (let i = 0; i < kClicks; i++) await app.poke('click', 100, 100);  // together they would press twice before they let go
  const { result, ms } = await app.ask('push', { path: t.package('two') });
  const soon = (await song() - before + 24) % 24;
  t.equal(result, 'swapped', 'the push');
  await until(async () => (await song() - before + 24) % 24 === kClicks, 3000, 'all clicks').catch(() => {});
  t.equal((await song() - before + 24) % 24, kClicks, 'songs further on');
  t.note(`swapped after ${ms} ms, with ${soon} of ${kClicks} clicks done by then`);

  // Nothing may be left over for the time when the old UI comes back.
  const after = await song();
  await app.ask('rollback');
  await sleep(500);
  t.equal(await song(), after, 'the song after the way back');
}
