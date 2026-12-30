// The app dies at bad moments. The next start has to work, with the last UI that was running well.
import { sleep } from '../lib/app.mjs';

export default async function (t) {
  let app = await t.app();
  const info = async () => (await app.ask('info'));
  const crash = async () => {
    await app.kill();
    const began = performance.now();
    app = await t.app({ same: true });
    return Math.round(performance.now() - began);
  };
  const push = async name => (await app.ask('push', { path: t.package(name) })).package;

  const good = await push('two');
  await sleep(3300);  // now it counts as running well
  const bad = await push('loops-on-click');
  await sleep(200);
  await app.poke('click', 90, 55);
  await app.event('rolled back');
  const ms = await crash();
  t.equal((await info()).current.id, good, 'after a crash');
  t.equal((await info()).history.find(p => p.id === bad).status, 'bad', 'the UI that got stuck');
  t.note(`the last good UI was back ${ms} ms after the app was started again`);

  // Dies right after a push: maybe because of the new UI, so it isn't trusted.
  await push('three');
  await crash();
  t.equal((await info()).current.id, good, 'after a crash right after a push');
  t.equal((await info()).history.find(p => p.name === 'three').status, 'new', 'the UI that was new');

  // Dies while a UI is loading.
  app.pipe.send({ op: 'push', path: t.package('no-hello') });
  await sleep(300);
  await crash();
  t.equal((await info()).current.id, good, 'after a crash in the middle of a swap');

  // That was the second start in a row that didn't last. A third one with the same UI would be asking for trouble.
  await crash();
  t.equal((await info()).current.status, 'builtin', 'after three crashes in a row');

  // Closed in good order, everything is remembered.
  await push('three');
  t.equal(await app.close(), 0, 'the exit code');
  app = await t.app({ same: true });
  t.equal((await info()).current.name, 'three', 'after closing');
  t.equal(await app.close(), 0, 'the exit code');
  app = await t.app({ same: true, args: ['--fresh'] });
  t.equal((await info()).current.status, 'builtin', 'with --fresh');
}
