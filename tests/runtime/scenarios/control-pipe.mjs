// Every op of the control pipe, and clients that don't behave.
import fs from 'node:fs';
import zlib from 'node:zlib';
import { connect, sleep, until, kApp } from '../lib/app.mjs';
import { windows } from '../lib/system.mjs';

// Width and height of a PNG file, and its colour at a point near the top.
function look(file, x, y) {
  const b = fs.readFileSync(file), parts = [];
  for (let at = 8; at < b.length; at += 12 + b.readUInt32BE(at)) if (b.toString('latin1', at + 4, at + 8) === 'IDAT') parts.push(b.subarray(at + 8, at + 8 + b.readUInt32BE(at)));
  const width = b.readUInt32BE(16), height = b.readUInt32BE(20), size = b[25] === 6 ? 4 : 3, raw = zlib.inflateSync(Buffer.concat(parts));
  let above = Buffer.alloc(width * size), row;
  for (let line = 0; line <= y; line++, above = row) {
    row = Buffer.from(raw.subarray(line * (width * size + 1) + 1, (line + 1) * (width * size + 1)));
    const filter = raw[line * (width * size + 1)];
    for (let i = 0; i < row.length; i++) {
      const left = i < size ? 0 : row[i - size], up = above[i], corner = i < size ? 0 : above[i - size];
      const [a, b, c] = [Math.abs(up - corner), Math.abs(left - corner), Math.abs(left + up - 2 * corner)];
      row[i] += filter === 1 ? left : filter === 2 ? up : filter === 3 ? left + up >> 1 : filter === 4 ? a <= b && a <= c ? left : b <= c ? up : corner : 0;
    }
  }
  return [width, height, '#' + row.toString('hex', x * size, x * size + 3)];
}

export default async function (t) {
  const app = await t.app();
  const announced = JSON.parse(fs.readFileSync(app.announcement, 'utf8'));
  const { pipe, ...rest } = announced;
  t.equal(rest, { app: kApp, pid: app.process.pid, title: 'Diastole Player' }, 'the announcement');
  t.match(pipe, windows ? /^\\\\\.\\pipe\\diastole\.com\.example\.player-test\.\d+$/ : /^\/.*\/diastole\.\d+\.[0-9a-f]{8}\.sock$/, 'the pipe');
  t.check(pipe.includes(`.${app.process.pid}`), 'the pipe has the number of the process');

  const info = await app.ask('info'), picture = t.path('picture.png');
  // With DIASTOLE_SCALE there's more or less room in the window, because it keeps its size. And then a page can be a pixel larger.
  const wanted = process.env.DIASTOLE_SCALE, size = wanted ? info.size : [1200, 800], pixels = size.map(v => Math.round(v * info.scale));
  const pictureIs = (color, what) => {
    const [w, h, corner] = look(picture, pixels[0] - 20, 20), more = wanted ? Math.ceil(info.scale) : 0;
    t.check(w - pixels[0] >= 0 && w - pixels[0] <= more && h - pixels[1] >= 0 && h - pixels[1] <= more && corner === color, `${what}: ${w} x ${h}, ${corner}, should be ${pixels.join(' x ')}, ${color}`);
  };
  t.equal(info.backend, t.backend, 'what draws the UI');
  t.equal([info.app, info.size, info.current.name, info.current.status], [kApp, size, 'player', 'builtin'], 'info');
  t.check(info.contract.commands.play && info.contract.source.includes('interface App'), 'info has the whole contract');

  const push = await app.ask('push', { path: t.package('two') });
  t.equal([push.result, push.stateReset, push.log], ['swapped', false, []], 'push');
  t.equal((await app.ask('info')).history.map(p => [p.id, p.name, p.status]), [[push.package, 'two', 'new']], 'history');
  t.check(fs.readFileSync((await app.ask('pull')).path).equals(fs.readFileSync(t.package('two'))), 'pull leads to the package');

  const { data, streams } = await app.ask('data');
  t.equal([Object.keys(data).length, data.tracks.length, data.playlists.length, data.tracks[0].artist], [9, 24, 4, 'Mira Solène'], 'data');
  t.check(streams.spectrum.length === 48 && streams.spectrum.some(v => v > 0.1), 'streams');
  t.equal((await app.state()).generation, 2, 'state');

  t.equal((await app.ask('capture', { path: picture })).path, picture, 'capture');
  pictureIs('#1a6030', 'the picture');

  const perf = await app.ask('perf', { ms: 800 });
  if (perf.screensAsleep) t.note('not tested: the frames in perf, because the screens are off or the computer is locked');
  t.check(perf.screensAsleep || (perf.fps > 15 && perf.frameMsMedian > 1 && perf.frameMsP95 >= perf.frameMsMedian), `frames in perf: ${JSON.stringify(perf)}`);
  t.check(perf.cpuPercent >= 0 && perf.memoryMB > 5, `perf: ${JSON.stringify(perf)}`);

  const back = await app.ask('rollback');
  t.equal([back.package === info.current.id, (await app.ask('info')).current.status], [true, 'builtin'], 'rollback');
  t.equal(await app.refused('rollback'), 'there is no earlier UI', 'rollback without a past');
  await app.ask('push', { path: t.package('two') });
  await app.ask('push', { path: t.package('three') });
  await app.ask('reset');
  t.equal((await app.ask('info')).current.status, 'builtin', 'reset');
  const { log, last } = await app.ask('log');
  t.check(log.some(l => l.l === 'warn' && l.m.startsWith('back to the UI "player"')), 'log');
  t.equal((await app.ask('log', { since: last })).log, [], 'log since the last line');

  // While the window is minimized: nothing is drawn, but everything still works.
  await app.poke('minimize');
  await sleep(300);
  const asleep = await app.ask('push', { path: t.package('three') });
  t.equal(asleep.result, 'swapped', 'push while minimized');
  await app.ask('capture', { path: picture });
  pictureIs('#803020', 'the picture while minimized');
  t.equal((await app.state()).generation, 2, 'state while minimized');
  await app.poke('restore');
  await sleep(200);
  t.equal((await app.state()).seen.currentId, 't3', 'after restoring');

  // Behind other windows, a page on macOS only draws when somebody needs it.
  if (process.platform === 'darwin') {
    await app.poke('cover');
    await until(async () => await app.poke('covered') === 'yes', 3000, 'the window is covered');
    t.equal((await app.ask('push', { path: t.package('two') })).result, 'swapped', 'push while covered');
    await app.ask('capture', { path: picture });
    pictureIs('#1a6030', 'the picture while covered');
    const fps = (await app.ask('perf', { ms: 800 })).fps;
    t.check(fps > 15, `${fps} frames per second while covered`);
    await app.ask('push', { path: t.package('three') });
    await app.poke('uncover');
    await sleep(200);
    t.equal((await app.state()).seen.currentId, 't3', 'after uncovering');
  }

  // Mistakes get an answer, too.
  t.equal(await app.refused('dance'), "unknown op 'dance'", 'unknown op');
  t.match(await app.refused('push', { path: 'two.dia' }), /full path/, 'relative path');
  t.match(await app.refused('capture', { path: windows ? 'Q:\\nowhere\\x.png' : '/nowhere/x.png' }), /can't write|couldn't be written/, 'bad path');
  t.match((await app.pipe.raw('{nonsense\n')).error, /isn't a JSON object/, 'nonsense');
  t.match((await app.pipe.raw('[]\n')).error, /isn't a JSON object/, 'not an object');

  // Many clients. One asks and leaves, one never reads, one sends a line without an end.
  const name = announced.pipe;
  const rude = await connect(name);
  rude.send({ op: 'perf', ms: 500 });
  rude.close();
  const deaf = await connect(name);
  deaf.socket.pause();
  for (let i = 0; i < 200; i++) deaf.socket.write('{"op":"info"}\n');
  const endless = await connect(name);
  const closed = new Promise(done => endless.socket.on('close', () => done('closed')));
  for (let i = 0; i < 20; i++) endless.socket.write('x'.repeat(1 << 20));
  t.equal(await Promise.race([closed, sleep(3000)]), 'closed', 'a client with an endless line');
  const others = await Promise.all(Array.from({ length: 8 }, () => connect(name)));
  t.equal((await Promise.all(others.map(o => o.send({ op: 'state' })))).map(a => a.ok && a.state !== null), Array(8).fill(true), 'eight clients at once');
  others.forEach(o => o.close());
  deaf.close();
  t.check((await app.ask('info')).ok, 'the app is fine');

  t.equal(await app.close(), 0, 'the exit code');
  t.check(!fs.existsSync(app.announcement), 'the announcement is gone');
}
