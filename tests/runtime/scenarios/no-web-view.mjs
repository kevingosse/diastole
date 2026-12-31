// The WebView2 runtime is missing on this PC: our own engine draws the UI, unless the app insists on a web view.
import { App, until } from '../lib/app.mjs';

export const only = ['engine'];

export default async function (t) {
  process.env.WEBVIEW2_BROWSER_EXECUTABLE_FOLDER = t.path('');  // there's no browser in it
  const start = (...args) => { const app = new App(t.bin, '--data', t.path('data' + args.length), '--ui', t.package('player'), ...args); t.cleanup(() => app.kill()); return app; };
  const [app, stubborn] = [start(), start('--backend', 'web')];
  delete process.env.WEBVIEW2_BROWSER_EXECUTABLE_FOLDER;
  const heard = what => stubborn.events.some(e => what.test(e)), missing = /WebView2 runtime isn't installed/;
  await until(() => heard(missing) || heard(/^(swapped|started)/), 15000, 'the message for an app that wants a web view');
  if (!heard(missing)) return t.note('not tested: WebView2 found its browser anyway. In a process with all rights it takes no notice of this variable.');
  await app.ready();
  t.equal((await app.ask('info')).backend, 'engine', 'what draws the first UI');
  t.equal((await app.ask('push', { path: t.package('two') })).result, 'swapped', 'the next one');
  const said = (await app.ask('log')).log.filter(line => line.m.includes("the WebView2 runtime isn't installed"));
  t.equal(said.length, 1, 'how often the log says why');
}
