// Starts diastole-preview and talks to it.
import { spawn } from 'node:child_process';
import path from 'node:path';

// With `hidden`, it runs on an invisible desktop, and hidden(line) hears about every window that opens there.
export function startPreview(t, { hidden } = {}) {
  const command = [path.join(t.bin, 'diastole-preview.exe'), '--data-dir', t.path('preview')];
  if (hidden) command.unshift(path.join(t.bin, 'dia-hidden.exe'));
  const process = spawn(command[0], command.slice(1), { stdio: ['pipe', 'pipe', hidden ? 'pipe' : 'inherit'] });
  const exited = new Promise(done => process.on('exit', done));
  t.cleanup(async () => { process.kill(); await exited; });

  const lines = (stream, use) => {
    let rest = '';
    stream.setEncoding('utf8').on('data', text => {
      const all = (rest + text).split(/\r?\n/);
      rest = all.pop();
      all.forEach(use);
    });
  };
  const waiting = new Map();
  let id = 0;
  lines(process.stdout, line => { const answer = JSON.parse(line); waiting.get(answer.id)?.(answer); });
  if (hidden) lines(process.stderr, hidden);

  const ask = (op, fields = {}) => new Promise(done => { waiting.set(++id, done); process.stdin.write(JSON.stringify({ id, op, ...fields }) + '\n'); });
  const value = async js => { const a = await ask('eval', { js }); return a.ok ? a.value : 'failed: ' + a.error; };
  return {
    ask, value,
    async click(selector) {
      const [x, y] = await value(`(() => { const r = document.querySelector(${JSON.stringify(selector)}).getBoundingClientRect(); return [r.x + r.width / 2, r.y + r.height / 2]; })()`);
      for (const type of ['move', 'down', 'up']) await ask('mouse', { type, x, y, button: 'left', clicks: 1 });
    },
    async key(name, mods) { for (const type of ['down', 'up']) await ask('key', { type, key: name, mods }); },
    // No more requests: it ends by itself. Returns the exit code.
    end() { process.stdin.end(); return exited; },
  };
}
