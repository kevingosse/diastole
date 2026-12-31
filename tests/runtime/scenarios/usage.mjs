// How much the app costs, all its processes together. Runs alone, so that nothing disturbs it.
import { sleep } from '../lib/app.mjs';

export const alone = true;

export default async function (t) {
  for (const [what, args] of [['idle', ['--paused']], ['playing', []]]) {
    const app = await t.app({ args });
    await sleep(6000);  // WebKit fades out its scrollbars for three seconds, and Chromium tidies up after the start
    // The first 60 % of the time only measure, without anything that draws.
    let perf, cheap = false;
    // A browser has some single things to do after its start. What never stops is there the third time, too.
    for (let i = 0; i < (what === 'idle' ? 3 : 1) && !cheap; i++) {
      perf = await app.ask('perf', { ms: 3000 });
      t.note(`${what}: ${perf.cpuPercent} % of one core, ${perf.memoryMB} MB private memory, ${perf.fps} fps, frames ${perf.frameMsMedian} ms (p95 ${perf.frameMsP95} ms)`);
      cheap = perf.cpuPercent < 3;
    }
    if (what === 'idle') t.check(cheap, 'idle is cheap');
    if (what === 'playing') continue;
    await app.poke('minimize');
    await sleep(1000);
    const hidden = await app.ask('perf', { ms: 3000 });
    t.note(`minimized: ${hidden.cpuPercent} % of one core, ${hidden.memoryMB} MB`);
    await app.kill();
  }
}
