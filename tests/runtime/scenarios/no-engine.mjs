// The engine's DLL is missing, or something that it needs: a web view draws every UI, and the log says why.
export const only = ['engine'];

export default async function (t) {
  const bin = t.some_of_bin('diastole-player.exe', 'diastole.dll', 'diastole_core.dll', 'dia-poke.exe');
  const app = await t.app({ bin });
  t.equal((await app.ask('info')).backend, 'web', 'what draws the first UI');
  t.equal((await app.ask('push', { path: t.package('two') })).result, 'swapped', 'the next one');
  const said = (await app.ask('log')).log.filter(line => /diastole_engine\.dll can't be loaded/.test(JSON.stringify(line)));
  t.check(said.length >= 1, `the reason in the log (${JSON.stringify(said)})`);
  t.note(JSON.stringify(said[0]));
}
