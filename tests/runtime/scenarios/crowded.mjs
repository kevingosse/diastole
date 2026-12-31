// More detail in one picture than the engine has room for: it says so, once and with the place, and the UI goes on.
import { App, sleep, until } from '../lib/app.mjs';

export const only = ['engine'];

export default async function (t) {
  const app = new App(t.bin, '--data', t.path('data'), '--backend', 'engine', '--ui', t.package('crowded'), '--paused');
  t.cleanup(() => app.kill());
  await app.ready();
  const warnings = async () => (await app.ask('log')).log.filter(l => l.l === 'warn' || l.l === 'error').map(l => l.m);
  const [first] = await until(async () => { const found = await warnings(); return found.length && found; }, 10000, 'the warning');
  t.note(first);
  t.check(/^Some shapes or letters are missing, the first ones in svg\.big\.scribble: /.test(first), 'the warning names the element');
  await sleep(2500);  // time for another cleanup of the texture
  t.equal((await warnings()).length, 1, 'number of warnings');
  t.equal((await app.ask('info')).current.name, 'crowded', 'the UI on screen');
}
