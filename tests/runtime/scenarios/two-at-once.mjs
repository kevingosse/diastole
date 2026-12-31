// The same app twice, and several previews at once. They share a data folder, and with it one browser.
import { sleep } from '../lib/app.mjs';
import { startPreview } from '../lib/preview.mjs';

export const only = ['web'];

export default async function (t) {
  const first = await t.app(), second = await t.app({ same: true });
  const name = async app => (await app.ask('info')).current.name;
  await first.ask('push', { path: t.package('two') });
  t.equal([await name(first), await name(second)], ['two', 'player'], 'one UI each');
  await Promise.all([1, 2, 3].map(async i => {
    t.equal((await first.ask('push', { path: t.package(i % 2 ? 'three' : 'two') })).result, 'swapped', 'the first app');
    t.equal((await second.ask('push', { path: t.package(i % 2 ? 'two' : 'three') })).result, 'swapped', 'the second app');
  }));
  t.equal([(await first.ask('state')).state.generation, (await second.ask('state')).state.generation], [5, 4], 'the states');

  // The first one started the browser. When it dies, the other one must not notice.
  await first.kill();
  await sleep(300);
  second.events.length = 0;
  t.equal((await second.ask('state')).state.generation, 4, 'after the first app died');
  t.equal((await second.ask('push', { path: t.package('two') })).result, 'swapped', 'a push after the first app died');
  t.equal(second.events.filter(e => !e.startsWith('swapped')), [], 'trouble');

  const drivers = [1, 2, 3].map(() => startPreview(t));
  const opened = await Promise.all(drivers.map((d, i) => d.ask('open', { package: t.package('wants-dialogs'), size: [500 + 100 * i, 400], scale: 1 })));
  t.equal(opened.map(o => o.ok), [true, true, true], 'three previews');
  t.equal(await Promise.all(drivers.map(d => d.value('innerWidth'))), [500, 600, 700], 'their sizes');
  t.equal(await Promise.all(drivers.map(d => d.end())), [0, 0, 0], 'their exit codes');
}
