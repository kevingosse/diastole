// Runs all tests of the runtime, several at a time, in about two minutes:
//
//   node tests/runtime/run.mjs [--backend web|engine|kit] [--bin <folder>] [--only <parts of names, with commas>] [--keep]
//
// Most of them run several times: with hand-written UIs in web views ("web"), with UIs built by the kit in web views ("kit"),
// and with the same ones in Diastole's own engine ("engine"), where that exists.
// Everything happens off screen. Nothing takes the focus, the mouse or the keyboard.
import { execFile, spawn, spawnSync } from 'node:child_process';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { isDeepStrictEqual } from 'node:util';
import { App, sleep } from './lib/app.mjs';
import { missing } from './lib/imports.mjs';
import { leftBehind, program, windows } from './lib/system.mjs';
import { pack } from './pack.mjs';

const here = import.meta.dirname, argument = name => { const i = process.argv.indexOf(name); return i > 0 ? process.argv[i + 1] : undefined; };
const bin = path.resolve(argument('--bin') ?? path.join(here, '../../build/bin'));
const only = argument('--only') ?? '', backends = (windows ? ['web', 'engine', 'kit'] : ['web', 'kit']).filter(b => b === (argument('--backend') ?? b));
const folder = fs.mkdtempSync(path.join(os.tmpdir(), 'diastole-tests-'));
// Tests at a time, and ms for one of them. A UI needs the graphics card or, on a virtual computer, two cores.
const kAtOnce = Math.min(8, Math.max(1, Math.floor(os.availableParallelism() / 2))), kLimit = 120000;
// Programs of a build with DIASTOLE_CHECKED write what they find into files with this name and their number.
const memory = path.join(folder, 'memory-error');
process.env.ASAN_OPTIONS = `log_path='${memory}'`;
const checker = 'clang_rt.asan_dynamic-x86_64.dll', checked = fs.existsSync(path.join(bin, checker));

// ---- the UIs ----
const sources = path.join(here, 'packages'), packages = backend => path.join(folder, 'packages-' + (backend === 'web' ? 'web' : 'kit'));
const ui = (backend, source, name, variables) => pack(path.join(sources, source), path.join(packages(backend), name + '.dia'), { name, ...variables });
for (const [name, color] of [['red', '#c02020'], ['green', '#20a040'], ['blue', '#2050c0']]) ui('web', 'probe', name, { color });
for (const [name, color] of [['player', '#7c5cff'], ['two', '#1a6030'], ['three', '#803020']]) ui('web', 'player', name, { color });
for (const name of fs.readdirSync(sources)) if (!['probe', 'player', 'shared', 'escapes'].includes(name)) ui('web', name, name);
// The kit needs some seconds. Meanwhile the other tests can begin.
const ready = { web: Promise.resolve() };
if (backends.some(b => b !== 'web')) {
  for (const name of ['garbage', 'no-hello']) ui('engine', name, name);  // what nobody could write with the kit
  ready.engine = ready.kit = new Promise((done, fail) => execFile(process.execPath, [path.join(here, 'uis.mjs'), packages('engine')], error => error ? fail(error) : done()));
}

// ---- one test in JavaScript ----
class Test {
  lines = [];
  failed = 0;
  #cleanups = [];
  constructor(name, kind) { this.name = name; this.packages = packages(kind); this.backend = kind === 'kit' ? 'web' : kind; this.folder = path.join(folder, name + '-' + kind); fs.mkdirSync(this.folder); }
  bin = bin;
  checked = checked;
  // A folder with only some of the programs.
  some_of_bin(...files) {
    const to = this.path('bin');
    fs.mkdirSync(to);
    for (const file of checked ? [...files, checker] : files) fs.copyFileSync(path.join(bin, file), path.join(to, file));
    return to;
  }
  path(name) { return path.join(this.folder, name); }
  write(name, text) { fs.writeFileSync(this.path(name), text); return this.path(name); }
  package(name, variables) { return variables ? pack(path.join(sources, name), this.path(name + '.dia'), { name, ...variables }).path : path.join(this.packages, name + '.dia'); }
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
    const p = spawn(program(bin, command[0]), command.slice(1));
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
native('core', '', 'dia-core-tests');
if (windows && !checked) jobs.push({ name: 'binaries-run-on-any-pc', backend: '', run: async () => { const lines = missing(bin); return { ok: !lines.length, lines: lines.map(l => '     FAILED: ' + l) }; } });
for (const backend of backends) {
  const tests = fs.existsSync(program(bin, 'dia-runtime-tests')) && backend !== 'kit';  // Linux has none of them yet
  for (const name of tests ? spawnSync(program(bin, 'dia-runtime-tests'), [backend, '--list'], { encoding: 'utf8' }).stdout.split(/\r?\n/).filter(Boolean) : []) {
    // What opens windows on the screen runs where nobody sees them.
    const hidden = name.startsWith('popups') ? ['dia-hidden', program(bin, 'dia-runtime-tests')] : ['dia-runtime-tests'];
    native(name, backend, ...hidden, backend, packages(backend), path.join(folder, 'native-' + backend), name);
  }
  for (const file of fs.readdirSync(path.join(here, 'scenarios'))) {
    const { default: body, alone = false, only = ['web', 'engine', 'kit'] } = await import('./scenarios/' + file), name = path.basename(file, '.mjs');
    if (only.includes(backend)) jobs.push({ name, backend, alone, run: async () => { const t = new Test(name, backend); await t.run(body); return { ok: !t.failed, lines: t.lines }; } });
  }
}

// How busy all cores were since `before`, in %. The times in the results depend on it.
const cores = () => os.cpus().reduce((sum, { times: { idle, ...busy } }) => { sum.idle += idle; for (const ms of Object.values(busy)) sum.busy += ms; return sum; }, { idle: 0, busy: 0 });
const load = before => { const now = cores(), busy = now.busy - before.busy; return Math.round(100 * busy / (busy + now.idle - before.idle)); };

const began = performance.now(), coresBefore = cores();
let bad = 0, count = 0, left_out = 0;
async function run(job) {
  await ready[job.backend];
  const start = performance.now(), { ok, lines } = await job.run();
  count++;
  if (!ok) bad++;
  if (lines.some(l => l.trimStart().startsWith('not tested:'))) left_out++;
  console.log([`${ok ? 'ok  ' : 'FAIL'} ${[job.backend, job.name.replaceAll(/[_-]/g, ' ')].filter(Boolean).join(': ')} (${((performance.now() - start) / 1000).toFixed(1)} s)`, ...lines].join('\n'));
}
const wanted = jobs.filter(j => only.split(',').some(part => j.name.includes(part) || j.name.replaceAll(/[_-]/g, ' ').includes(part)));
const together = wanted.filter(j => !j.alone);
await Promise.all(Array.from({ length: kAtOnce }, async () => { while (together.length) await run(together.shift()); }));
for (const job of wanted.filter(j => j.alone)) await run(job);

for (const file of fs.readdirSync(folder).filter(f => f.startsWith(path.basename(memory)))) {
  bad++;
  console.log('FAIL ' + fs.readFileSync(path.join(folder, file), 'utf8').split(/\r?\n/).filter(l => /ERROR|^(READ|WRITE) |^ +#\d+ .* in dia|^[a-z].* here:/.test(l)).slice(0, 40).join('\n     '));
}

// Nothing may be left behind. The browser needs a moment to notice that its app is gone.
let processes = leftBehind(folder);
for (let i = 0; i < 5 && processes.length; i++) { await sleep(1000); processes = leftBehind(folder); }
if (processes.length) { bad++; console.log(`FAIL processes left behind: ${processes.join(', ')}`); }
if (process.argv.includes('--keep')) console.log('kept ' + folder);
else fs.rmSync(folder, { recursive: true, force: true, maxRetries: 20, retryDelay: 200 });

console.log(`${count} tests, ${bad} failed, ${left_out ? `${left_out} left something out (see "not tested"), ` : ''}${Math.round((performance.now() - began) / 1000)} s. The computer was ${load(coresBefore)} % busy, other programs included.`);
process.exit(bad ? 1 : 0);
