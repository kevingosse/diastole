// Runs all tests of the runtime, several at a time, in about two minutes:
//
//   node tests/runtime/run.mjs [--backend web|engine] [--bin <folder>] [--only <part of a name>] [--keep]
//
// Most of them run twice: with hand-written UIs in web views, and with UIs built by the kit in Diastole's own engine.
// Everything happens off screen. Nothing takes the focus, the mouse or the keyboard.
import { execFile, spawn, spawnSync } from 'node:child_process';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { isDeepStrictEqual } from 'node:util';
import { App, sleep } from './lib/app.mjs';
import { pack } from './pack.mjs';

const here = import.meta.dirname, argument = name => { const i = process.argv.indexOf(name); return i > 0 ? process.argv[i + 1] : undefined; };
const bin = path.resolve(argument('--bin') ?? path.join(here, '../../build/bin'));
const only = argument('--only') ?? '', backends = ['web', 'engine'].filter(b => b === (argument('--backend') ?? b));
const folder = fs.mkdtempSync(path.join(os.tmpdir(), 'diastole-tests-'));
const kAtOnce = 8, kLimit = 120000;  // tests at a time, ms for one of them

// ---- the UIs ----
const sources = path.join(here, 'packages'), packages = backend => path.join(folder, 'packages-' + backend);
const ui = (backend, source, name, variables) => pack(path.join(sources, source), path.join(packages(backend), name + '.dia'), { name, ...variables });
for (const [name, color] of [['red', '#c02020'], ['green', '#20a040'], ['blue', '#2050c0']]) ui('web', 'probe', name, { color });
for (const [name, color] of [['player', '#7c5cff'], ['two', '#1a6030'], ['three', '#803020']]) ui('web', 'player', name, { color });
for (const name of fs.readdirSync(sources)) if (!['probe', 'player', 'shared', 'escapes'].includes(name)) ui('web', name, name);
// The kit needs some seconds. Meanwhile the other tests can begin.
const ready = { web: Promise.resolve() };
if (backends.includes('engine')) {
  for (const name of ['garbage', 'no-hello']) ui('engine', name, name);  // what nobody could write with the kit
  ready.engine = new Promise((done, fail) => execFile(process.execPath, [path.join(here, 'uis.mjs'), packages('engine')], error => error ? fail(error) : done()));
}

// ---- one test in JavaScript ----
class Test {
  lines = [];
  failed = 0;
  #cleanups = [];
  constructor(name, backend) { this.name = name; this.backend = backend; this.folder = path.join(folder, name + '-' + backend); fs.mkdirSync(this.folder); }
  bin = bin;
  path(name) { return path.join(this.folder, name); }
  write(name, text) { fs.writeFileSync(this.path(name), text); return this.path(name); }
  package(name, variables) { return variables ? pack(path.join(sources, name), this.path(name + '.dia'), { name, ...variables }).path : path.join(packages(this.backend), name + '.dia'); }
  cleanup(f) { this.#cleanups.push(f); }

  // Starts the demo app and waits for its first UI. `same`: with the data of the one before. `bin`: the folder it's in.
  async app({ args = [], same = false, bin = this.bin } = {}) {
    if (!same) this.data = this.path('data-' + this.#cleanups.length);
    const app = new App(bin, '--data', this.data, '--backend', this.backend, '--ui', this.package('player'), ...args);
    this.cleanup(() => app.kill());
    await app.ready();
    return app;
  }

  note(text) { this.lines.push('     ' + text); }
  check(ok, what) {
    if (!ok) { this.failed++; this.lines.push(`     FAILED: ${what}`); }
    return ok;
  }
  equal(is, expected, what) {
    const text = v => JSON.stringify(v)?.slice(0, 600);
    return this.check(isDeepStrictEqual(is, expected), `${what}: is ${text(is)}, should be ${text(expected)}`);
  }
  match(text, pattern, what) { return this.check(pattern.test(text), `${what}: ${JSON.stringify(text)} doesn't match ${pattern}`); }

  async run(body) {
    let limit;
    const too_long = new Promise((_, fail) => { limit = setTimeout(() => fail(new Error(`still running after ${kLimit / 1000} s`)), kLimit); });
    try { await Promise.race([body(this), too_long]); } catch (error) { this.check(false, error.stack); }
    clearTimeout(limit);
    for (const f of this.#cleanups.reverse()) await f();
  }
}

// ---- all tests ----
const jobs = [];
const native = (name, backend, ...command) => jobs.push({
  name, backend, alone: name.includes('without_a_glitch'),  // the next test would cost it frames
  run: () => new Promise(done => {
    const p = spawn(path.join(bin, command[0]), command.slice(1));
    let text = '';
    for (const stream of [p.stdout, p.stderr]) stream.setEncoding('utf8').on('data', part => { text += part; });
    const limit = setTimeout(() => { text += `\n     FAILED: still running after ${kLimit / 1000} s`; p.kill(); }, kLimit);
    p.on('exit', code => {
      clearTimeout(limit);
      // Only what is worth reading: findings and failures.
      const lines = text.split(/\r?\n/).filter(l => l.startsWith('  ') || l.startsWith('FAIL') || /^\d+ tests/.test(l) && command.length < 3).map(l => '   ' + l);
      done({ ok: code === 0, lines });
    });
  }),
});
native('core', '', 'dia-core-tests.exe');
for (const backend of backends) {
  for (const name of spawnSync(path.join(bin, 'dia-runtime-tests.exe'), [backend, '--list'], { encoding: 'utf8' }).stdout.split(/\r?\n/).filter(Boolean)) {
    // What opens windows on the screen runs where nobody sees them.
    const hidden = name.startsWith('popups') ? ['dia-hidden.exe', path.join(bin, 'dia-runtime-tests.exe')] : ['dia-runtime-tests.exe'];
    native(name, backend, ...hidden, backend, packages(backend), path.join(folder, 'native-' + backend), name);
  }
  for (const file of fs.readdirSync(path.join(here, 'scenarios'))) {
    const { default: body, alone = false, only = ['web', 'engine'] } = await import('./scenarios/' + file), name = path.basename(file, '.mjs');
    if (only.includes(backend)) jobs.push({ name, backend, alone, run: async () => { const t = new Test(name, backend); await t.run(body); return { ok: !t.failed, lines: t.lines }; } });
  }
}

// How busy all cores were since `before`, in %. The times in the results depend on it.
const cores = () => os.cpus().reduce((sum, { times: { idle, ...busy } }) => { sum.idle += idle; for (const ms of Object.values(busy)) sum.busy += ms; return sum; }, { idle: 0, busy: 0 });
const load = before => { const now = cores(), busy = now.busy - before.busy; return Math.round(100 * busy / (busy + now.idle - before.idle)); };

const began = performance.now(), coresBefore = cores();
let bad = 0, count = 0;
async function run(job) {
  await ready[job.backend];
  const start = performance.now(), { ok, lines } = await job.run();
  count++;
  if (!ok) bad++;
  console.log([`${ok ? 'ok  ' : 'FAIL'} ${[job.backend, job.name.replaceAll(/[_-]/g, ' ')].filter(Boolean).join(': ')} (${((performance.now() - start) / 1000).toFixed(1)} s)`, ...lines].join('\n'));
}
const wanted = jobs.filter(j => j.name.includes(only) || j.name.replaceAll(/[_-]/g, ' ').includes(only));
const together = wanted.filter(j => !j.alone);
await Promise.all(Array.from({ length: kAtOnce }, async () => { while (together.length) await run(together.shift()); }));
for (const job of wanted.filter(j => j.alone)) await run(job);

// Nothing may be left behind. The browser needs a moment to notice that its app is gone.
const left = () => spawnSync('powershell', ['-NoProfile', '-Command',
  `@(Get-CimInstance Win32_Process | Where-Object { $_.Name -match '^(msedgewebview2|diastole-|dia-)' -and $_.CommandLine -like '*${path.basename(folder)}*' }).ProcessId -join ' '`], { encoding: 'utf8' }).stdout.trim();
let processes = left();
for (let i = 0; i < 5 && processes; i++) { await sleep(1000); processes = left(); }
if (processes) { bad++; console.log(`FAIL processes left behind: ${processes}`); }
if (process.argv.includes('--keep')) console.log('kept ' + folder);
else fs.rmSync(folder, { recursive: true, force: true, maxRetries: 20, retryDelay: 200 });

console.log(`${count} tests, ${bad} failed, ${Math.round((performance.now() - began) / 1000)} s. The PC was ${load(coresBefore)} % busy, other programs included.`);
process.exit(bad ? 1 : 0);
