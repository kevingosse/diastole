// Every broken UI has to end with a working one on screen, and with a reason that helps.
import { live } from '../../../kit/src/commands.mjs';
import { sleep, until } from '../lib/app.mjs';

const kButton = [90, 55];  // in the packages with a button

export default async function (t) {
  const app = await t.app(), engine = t.backend === 'engine', kit = engine || t.packages.endsWith('kit');  // who built the UIs
  const good = (await app.ask('push', { path: t.package('two') })).package;
  const works = async name => {
    const { current } = await app.ask('info');
    t.equal(current.id, good, `after ${name}, the good UI is on screen`);
    t.check((await app.state()).seen.tracks.length === 24, `after ${name}, it answers`);
  };

  // Those that never make it to the screen.
  for (const [name, reason, patience] of [
    ['throws-on-load', kit ? /^it gave up: .*title/ : /^its script failed while loading: (Uncaught )?TypeError: .*title.* \(web\/app\.js:4:\d+\)$/, 0],
    ['no-hello', /^it didn't say hello within 5 s/, 5000],
    ['loops-on-mount', /^it didn't mount within 3 s/, 6000],  // twice 3 s: it gets a second chance without the old state
    ['mounts-blank', /^it mounted, but shows nothing$/, 0],
    ['logs-forever', /^it flooded the app with messages$/, 0],
  ]) {
    app.events.length = 0;
    const began = performance.now(), answer = await app.ask('push', { path: t.package(name) });
    t.equal(answer.result, 'rejected', name);
    t.match(answer.reason, reason, name);
    t.check(performance.now() - began < patience + 4000, `${name} is refused in time`);  // a tenth of that on a quiet PC
    t.equal((await app.event('rejected')).reason, answer.reason, `the event about ${name}`);
    t.note(`${name}: refused after ${answer.ms} ms: ${answer.reason}`);
    await works(name);
  }

  // One that only fails with an old state gets a second chance without it.
  const fresh = await app.ask('push', { path: t.package('breaks-on-old-state') });
  t.equal([fresh.result, fresh.stateReset], ['swapped', true], 'breaks-on-old-state');
  t.equal((await app.state()).fresh, true, 'its state');
  t.note(`breaks-on-old-state: on screen after ${fresh.ms} ms, without the old state`);
  await app.ask('rollback');
  await works('breaks-on-old-state');

  // Those that fail later.
  for (const [name, reason] of [['loops-on-click', /^it didn't answer for 3 s: its script seems to be stuck$/], ['goes-blank', /^it went blank$/]]) {
    t.equal((await app.ask('push', { path: t.package(name) })).result, 'swapped', name);
    await sleep(200);
    app.events.length = 0;
    const began = performance.now();
    await app.poke('click', ...kButton);
    // Somebody who asks for a picture just then learns what happened.
    const said = name === 'loops-on-click' && live({ app: String(app.process.pid) }).then(() => 'a picture', error => error.message);
    const event = await app.event('rolled back');
    t.match(event.reason, reason, name);
    if (said) t.match(await said, new RegExp(`^the UI "${name}" failed: ${event.reason}\\. .+ shows the UI "two" again$`), 'what diastole live says');
    t.note(`${name}: ${event.reason}. The previous UI was back ${Math.round(performance.now() - began)} ms after the click`);
    await works(name);
    const { history } = await app.ask('info');
    t.equal([history.find(p => p.name === name).status, history.find(p => p.name === name).reason], ['bad', event.reason], `${name} in the history`);
  }

  if (engine) {
    // Mistakes in a timer, a promise or an event handler end what they're in, and nothing else.
    t.equal((await app.ask('push', { path: t.package('throws-later') })).result, 'swapped', 'throws-later');
    await sleep(300);
    await app.poke('click', ...kButton);
    await until(async () => (await app.state()).clicks === 1, 5000, 'the click');
    const { log } = await app.ask('log');
    for (const where of ['timer', 'promise', 'click']) t.check(log.some(l => l.l === 'error' && l.m.includes('a mistake in a ' + where)), `the mistake in a ${where} is in the log`);
    await app.ask('rollback');
    await works('throws-later');
  }

  // Nonsense is harmless. A flood isn't, so it ends.
  const before = (await app.ask('data')).data;
  t.equal((await app.ask('push', { path: t.package('garbage') })).result, 'swapped', 'garbage');
  await sleep(500);
  t.equal(await app.state(), { polite: false }, 'garbage lives');
  const after = (await app.ask('data')).data;
  t.equal({ ...after, positionSec: 0 }, { ...before, positionSec: 0 }, 'garbage changed nothing in the app');
  const { log } = await app.ask('log');
  t.check(log.some(l => l.m.includes("it called 'formatDisk', which the app doesn't have")), 'unknown commands are in the log');
  t.check(log.some(l => l.m.includes('play(): id should be a string, not 5')), 'wrong arguments are in the log');
  await app.ask('rollback');
  await works('garbage');
  app.events.length = 0;
  t.equal((await app.ask('push', { path: t.package('floods') })).result, 'swapped', 'floods');
  t.equal((await app.event('rolled back')).reason, 'it flooded the app with messages', 'floods');
  await works('floods');

  // Files that aren't packages, or not for this app.
  t.match((await app.ask('push', { path: t.write('empty.dia', '') })).reason, /^malformed package/, 'an empty file');
  t.match((await app.ask('push', { path: t.package('red') })).reason, /^it uses what this app doesn't offer: data 'order'.*, command 'report'/, 'for another app');
  await works('all of them');
  await until(async () => (await app.ask('log')).log.length, 5000, 'the log');
}
