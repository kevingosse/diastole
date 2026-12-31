// A canvas that looks the same for a second is hardly drawn any more, but it's up to date as soon as something changes.
import { sleep } from '../lib/app.mjs';
import { blocks } from '../lib/pictures.mjs';

export const only = ['engine', 'kit'];

export default async function (t) {
  const app = await t.app({ args: ['--ui', t.package('resting'), '--paused'] });
  const click = async y => { await app.poke('click', 50, y); await sleep(500); return app.state(); };
  const shows = async (name, color) => {
    const path = t.path(name + '.png'), { scale } = await app.ask('info');
    await app.ask('capture', { path });
    const { w, mean } = await blocks(path), at = Math.floor(120 * scale / 8) * w + Math.floor(50 * scale / 8);
    t.check(mean[at].every((v, i) => Math.abs(v - color[i]) < 30), `${name}: the canvas shows ${mean[at].map(Math.round)}, should be ${color}`);
  };

  await sleep(3000);  // time to settle, and a second to notice
  const { counted: before, times: earlier } = await click(15);
  await sleep(2000);
  const { counted: after, times } = await click(15), seconds = (times.at(-1) - earlier.at(-1)) / 1000;
  const often = Object.fromEntries(Object.keys(after).map(name => [name, (after[name] - before[name]) / seconds]));
  t.note('drawn per second: ' + Object.entries(often).map(([name, n]) => `${name} ${n.toFixed(1)}`).join(', '));
  const awake = [];
  times.forEach((time, i) => {
    if (i && time - times[i - 1] < 60) awake.at(-1)[1] = time; else awake.push([time, time]);
  });
  t.note(`"shapes" was drawn on every frame from ${awake.filter(([from, to]) => to > from).map(([from, to]) => `${from} to ${to}`).join(' and ')} ms, the last time after ${times.at(-1)} ms`);
  for (const name of ['fill', 'settle', 'shapes', 'text']) t.check(often[name] > 1 && often[name] < 11, `"${name}" rests`);
  for (const name of ['dice', 'always']) t.check(often[name] > 11, `"${name}" doesn't rest`);
  await shows('first', [230, 26, 26]);

  await click(45);
  await shows('reactive', [128, 230, 26]);
  await sleep(2000);
  const { waits } = await click(75);
  await shows('plain', [26, 230, 230]);
  t.note(`drawn again after ${waits.reactive} ms because of a $state variable, after ${waits.plain} ms because of any other`);
  t.check(waits.reactive < 100, 'something reactive counts at once');
  t.check(waits.plain < 300, 'everything else soon');
}
