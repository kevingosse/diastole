// Direct3D doesn't work on this PC, not even in software: a web view draws every UI, and nobody notices.
import fs from 'node:fs';
import path from 'node:path';

export const only = ['engine'];

export default async function (t) {
  const bin = t.path('bin');
  fs.mkdirSync(bin);
  for (const file of ['diastole-player.exe', 'diastole.dll', 'diastole_engine.dll', 'dia-poke.exe']) fs.copyFileSync(path.join(t.bin, file), path.join(bin, file));
  fs.copyFileSync(path.join(t.bin, 'dia-no-graphics.dll'), path.join(bin, 'd3d11.dll'));

  const app = await t.app({ bin }), backend = async () => (await app.ask('info')).backend;
  t.equal(await backend(), 'web', 'what draws the first UI');
  const said = (await app.ask('log')).log.filter(line => /Direct3D/.test(JSON.stringify(line)));
  t.equal(said.length, 1, `the reason in the log (${JSON.stringify(said)})`);
  await app.poke('click', 170, 192);
  await app.poke('type', 'o');
  const { ms, result, stateReset } = await app.ask('push', { path: t.package('two') });
  t.equal([result, stateReset, await backend(), (await app.state()).filter], ['swapped', false, 'web', 'o'], 'the next one');
  t.note(`the first UI after the change came within ${Math.round(ms)} ms`);
  t.equal(app.events.filter(e => /^(rejected|rolled back|error)/.test(e)), [], 'trouble');
}
