// What a UI can do with somebody's click: no dialog, no window, no download. It runs on an invisible desktop.
import { sleep } from '../lib/app.mjs';
import { startPreview } from '../lib/preview.mjs';

export const only = ['web'];

export default async function (t) {
  const windows = [];
  const driver = startPreview(t, { hidden: line => { if (line.startsWith('window: ')) windows.push(line.slice(8)); } });
  t.check((await driver.ask('open', { package: t.package('wants-dialogs'), size: [800, 600], scale: 1 })).ok, 'open');
  // A click does count, or all this would prove nothing.
  await driver.click('#button');
  t.equal(await driver.value('[navigator.userActivation.isActive, test.left()]'), [true, 20], 'a click');
  for (let left = 20; left > 0; left--) {
    await sleep(150);
    await driver.click('#button');
  }
  await sleep(1000);
  const results = await driver.value('test.results');
  t.equal([Object.keys(results).length, Object.entries(results).filter(([, r]) => r.startsWith('WORKED'))], [21, []], 'the results');
  t.equal((await driver.value('[innerWidth, innerHeight, document.pointerLockElement === null]')), [800, 600, true], 'the page');
  // The driver's own window, and what Windows puts on every desktop.
  t.equal(windows.filter(w => !/^(DiastolePreview|PreviewWindow|UAC|IME|Default IME|MSCTFIME)/.test(w)), [], 'windows on the desktop');
  t.check(windows.some(w => /^(Diastole)?Preview/.test(w)), 'the list of windows works');
  await driver.end();
}
