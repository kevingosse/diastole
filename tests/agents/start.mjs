// Sets up a trial: can an agent that only has our guide write the UI that a user asks for?
//
//   node tests/agents/start.mjs <player|vitals|board|home> <folder>
//
// The folder gets the agent's tools and a place for its work. The app starts with a bare UI, out of sight, and what to tell
// the agent is printed. The app runs as long as this command does. With a folder of an earlier trial, only the app starts,
// with the UI it had. See README.md. Windows only, because that's where the bench app is.
import { execFileSync, spawn } from 'node:child_process';
import fs from 'node:fs';
import path from 'node:path';

const here = import.meta.dirname, root = path.join(here, '../..');
const [name, target] = process.argv.slice(2);
if (!target || !fs.existsSync(path.join(here, name, 'brief.md'))) throw new Error('usage: node start.mjs <player|vitals|board|home> <folder>');
const folder = path.resolve(target), app = path.join(folder, 'app'), work = path.join(folder, 'work'), tools = path.join(folder, 'tools');
const at = (...names) => path.join(app, ...names), fresh = !fs.existsSync(app);

if (fresh) {
  // The app's side: what its author would have written.
  const source = name === 'player' ? path.join(root, 'demo/player') : path.join(here, name);
  fs.mkdirSync(at('ui'), { recursive: true });
  for (const file of ['app.host.ts', 'app.mock.ts', 'app.data.json']) fs.copyFileSync(path.join(source, file), at(file));
  fs.copyFileSync(path.join(here, name, 'App.svelte'), at('ui/App.svelte'));
  const kit = (...args) => execFileSync(process.execPath, [path.join(root, 'kit/src/cli.mjs'), ...args], { cwd: app });
  kit('contract', 'app.host.ts', '--out', 'contract.json');
  kit('build', '--out', 'ui.dia', 'ui');
  // The agent's side.
  execFileSync(process.execPath, [path.join(root, 'kit/pack.mjs'), tools]);
  fs.mkdirSync(work);
}
// A copy, so that the toolkit can be built again while the trial goes on.
if (!fs.existsSync(at('bin'))) fs.cpSync(path.join(root, 'build/bin'), at('bin'), { recursive: true });

const { streams } = JSON.parse(fs.readFileSync(at('contract.json'), 'utf8')), log = fs.openSync(at('log.txt'), 'a');
const [program, ...args] = name === 'player'
  ? ['diastole-player', '--backend', 'engine', '--background', '--ui', at('ui.dia'), '--data', at('data')]
  : ['diastole-bench', at('ui.dia'), at('contract.json'), 'engine', '--background', `--app=com.example.${name}`, `--data=${at('data')}`, ...fresh ? [] : ['--resume'],
      ...Object.entries(streams).map(([stream, { length }]) => `--moves=${stream}:${length}`),
      ...Object.entries(JSON.parse(fs.readFileSync(at('app.data.json'), 'utf8'))).map(([member, value]) => `${member}=${JSON.stringify(value)}`)];
const running = spawn(at('bin', program), args, { stdio: ['ignore', log, log] });
running.on('exit', code => console.log(`the app has ended with ${code}`));

const text = fs.readFileSync(path.join(here, 'prompt.md'), 'utf8');
console.log(`The app runs as process ${running.pid}. This is for the agent:\n`);
console.log(text.replaceAll('{{tool}}', path.join(tools, 'diastole.exe')).replaceAll('{{work}}', work).replaceAll('{{app}}', `com.example.${name}`)
  .replaceAll('{{commands}}', name === 'player' ? '' : " The app is a test version: in it, the UI's commands do nothing yet. In pictures from `shot` they work.")
  .replaceAll('{{brief}}', fs.readFileSync(path.join(here, name, 'brief.md'), 'utf8').trim()));
