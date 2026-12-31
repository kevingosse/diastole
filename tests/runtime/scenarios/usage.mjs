// How much the app costs, all its processes together. Runs alone, so that nothing disturbs it.
import { sleep } from '../lib/app.mjs';
import { windows } from '../lib/system.mjs';

export const alone = true;

export default async function (t) {
  for (const [what, args] of [['idle', ['--paused']], ['playing', []]]) {
    const app = await t.app({ args });
    await sleep(windows ? 2000 : 6000);  // WebKit shows its scrollbars at first and fades them out for three seconds
    // The first 60 % of the time only measure, without anything that draws.
    const perf = await app.ask('perf', { ms: 3000 });
    t.note(`${what}: ${perf.cpuPercent} % of one core, ${perf.memoryMB} MB private memory, ${perf.fps} fps, frames ${perf.frameMsMedian} ms (p95 ${perf.frameMsP95} ms)`);
    if (what === 'idle') t.check(perf.cpuPercent < 3, 'idle is cheap');
    if (what === 'playing') continue;
    await app.poke('minimize');
    await sleep(1000);
    const hidden = await app.ask('perf', { ms: 3000 });
    t.note(`minimized: ${hidden.cpuPercent} % of one core, ${hidden.memoryMB} MB`);
    await app.kill();
  }
}
