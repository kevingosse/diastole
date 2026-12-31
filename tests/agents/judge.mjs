// Looks at the result of a trial: the same UI in the web view and in the engine, side by side, and what both cost.
//
//   node tests/agents/judge.mjs <folder of the trial> [more folders]
//
// Writes judge.png into the folder: web view, engine, and where they differ (10 times as strong). Compares means of small
// blocks, because web views draw letters on opaque pages with coloured edges, and the engine doesn't.
import { execFileSync, spawn } from 'node:child_process';
import fs from 'node:fs';
import path from 'node:path';
import { setTimeout as sleep } from 'node:timers/promises';
import { ask, runningApps } from '../../kit/src/pipe.mjs';
import { decode, encode } from '../../kit/src/preview/png.mjs';

const root = path.join(import.meta.dirname, '../..'), bin = path.join(root, 'build/bin'), kBlock = 4;

// Shows the UI out of sight. With `moving`, the player plays, and the streams of the others change.
async function show(folder, backend, moving) {
  const at = (...names) => path.join(folder, ...names), { streams } = JSON.parse(fs.readFileSync(at('app/contract.json'), 'utf8'));
  const player = Object.hasOwn(streams, 'spectrum'), data = at(`app/judge-${backend}`);
  const app = spawn(path.join(bin, player ? 'diastole-player.exe' : 'diastole-bench.exe'), player
    ? ['--ui', at('app/judge.dia'), '--backend', backend, '--fresh', '--background', '--data', data, ...(moving ? [] : ['--paused'])]
    : [at('app/judge.dia'), at('app/contract.json'), backend, '--background', '--app=com.example.judge', `--data=${data}`,
        ...(moving ? Object.entries(streams).map(([stream, { length }]) => `--moves=${stream}:${length}`) : []),
        ...Object.entries(JSON.parse(fs.readFileSync(at('app/app.data.json'), 'utf8'))).map(([member, value]) => `${member}=${JSON.stringify(value)}`)], { stdio: 'ignore' });
  for (let i = 0; i < 300; i++) {
    const found = runningApps().find(a => a.pid === app.pid), info = found && await ask(found, 'info').catch(() => undefined);
    if (info?.current) return { app: found, info, end: () => app.kill() };
    await sleep(100);
  }
  app.kill();
  throw new Error(`${folder}: no UI in ${backend}`);
}

async function judge(folder) {
  const at = (...names) => path.join(folder, ...names), pictures = [], costs = [];
  console.log(execFileSync(process.execPath, [path.join(root, 'kit/src/cli.mjs'), 'build', '--out', at('app/judge.dia'), at('work')], { encoding: 'utf8' }).trim());
  for (const backend of ['web', 'engine']) {
    for (const moving of [false, true]) {
      const { app, info, end } = await show(folder, backend, moving);
      try {
        await sleep(6000);  // opening animations are over
        if (!moving) {
          await ask(app, 'capture', { path: at(`app/${backend}.png`) });
          pictures.push(decode(fs.readFileSync(at(`app/${backend}.png`))));
        }
        const perf = await ask(app, 'perf', { ms: 3000 });
        costs.push(`${backend}, ${moving ? 'moving' : 'still'}: ${perf.cpuPercent} % of one core, ${perf.memoryMB} MB`);
        const { log } = await ask(app, 'log'), trouble = log.filter(l => l.l !== 'log' && l.l !== 'info');
        if (info.backend !== backend || trouble.length) console.log(`  ${backend}:`, info.backend, JSON.stringify(trouble).slice(0, 500));
      } finally { end(); }
    }
  }
  const [a, b] = pictures, { width, height } = a, sheet = Buffer.alloc(width * height * 3 * 4, 255);
  const put = (part, x, y, c, value) => { sheet[4 * (y * width * 3 + part * width + x) + c] = value; };
  let sum = 0, far = 0;
  for (let y = 0; y < height; y += kBlock) for (let x = 0; x < width; x += kBlock) {
    let most = 0;
    for (let c = 0; c < 3; c++) {
      let d = 0, count = 0;
      for (let v = y; v < Math.min(height, y + kBlock); v++) for (let u = x; u < Math.min(width, x + kBlock); u++, count++) {
        const i = 4 * (v * width + u) + c;
        d += a.data[i] - b.data[i];
        put(0, u, v, c, a.data[i]);
        put(1, u, v, c, b.data[i]);
      }
      d = Math.abs(d / count);
      for (let v = y; v < Math.min(height, y + kBlock); v++) for (let u = x; u < Math.min(width, x + kBlock); u++) put(2, u, v, c, 255 - Math.min(255, 10 * d));
      sum += d;
      most = Math.max(most, d);
    }
    if (most > 24) far++;
  }
  const blocks = Math.ceil(width / kBlock) * Math.ceil(height / kBlock);
  fs.writeFileSync(at('judge.png'), encode({ width: width * 3, height, data: sheet }));
  console.log(`  mean difference ${(sum / blocks / 3).toFixed(3)} of 255, ${(100 * far / blocks).toFixed(3)} % of the area differs clearly\n  ${costs.join('\n  ')}\n  ${at('judge.png')}`);
}

for (const folder of process.argv.slice(2)) {
  console.log(folder);
  await judge(path.resolve(folder));
}
