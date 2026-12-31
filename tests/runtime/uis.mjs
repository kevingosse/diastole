// Builds the UIs in uis/ with the kit. Every package has a variant for the engine and one for web views.
//
//   node uis.mjs <folder for the packages>
//
// That takes some seconds, so the runner does it in a process of its own while other tests run.
import fs from 'node:fs';
import path from 'node:path';
import { check, formatProblems } from '../../kit/src/check/index.mjs';
import { build } from '../../kit/src/compile/index.mjs';
import { readPackage, writePackage } from '../../kit/src/compile/package.mjs';
import { readContract } from '../../kit/src/contract.mjs';

const root = path.join(import.meta.dirname, 'uis'), out = path.resolve(process.argv[2]);
const contract = file => readContract(fs.readFileSync(file, 'utf8'));
const tests = contract(path.join(root, 'probe.host.ts')), player = contract(path.join(import.meta.dirname, '../../demo/player/app.host.ts'));

async function make(source, name, color, contract) {
  const text = fs.readFileSync(path.join(root, source + '.svelte'), 'utf8').replaceAll('{{name}}', name).replaceAll('{{color}}', color);
  const project = { root, name, contract, files: [{ name: 'App.svelte', text }], assets: [] };
  // They have to follow the same rules as everybody's.
  const mistakes = (await check(project)).filter(p => p.level === 'error');
  if (mistakes.length) throw new Error(`${source}.svelte\n${formatProblems(mistakes)}`);
  const { bytes } = await build(project);
  fs.writeFileSync(path.join(out, name + '.dia'), bytes);
  return bytes;
}
// The same UI for web views only.
function without_engine(bytes, name) {
  const { header, files } = readPackage(bytes);
  const web = [...files].filter(([file]) => !file.startsWith('engine/')).map(([path, bytes]) => ({ path, bytes }));
  fs.writeFileSync(path.join(out, name + '.dia'), writePackage({ ...header, name }, web).bytes);
}

fs.mkdirSync(out, { recursive: true });
for (const [name, color] of [['red', '#c02020'], ['green', '#20a040'], ['blue', '#2050c0']]) {
  const bytes = await make('probe', name, color, tests);
  if (name === 'green') without_engine(bytes, 'green-web');
}
for (const [name, color] of [['player', '#7c5cff'], ['two', '#1a6030'], ['three', '#803020']]) {
  const bytes = await make('player', name, color, player);
  if (name === 'three') without_engine(bytes, 'three-web');
}
for (const file of fs.readdirSync(root)) {
  const name = path.basename(file, '.svelte');
  if (file.endsWith('.svelte') && !['probe', 'player'].includes(name)) await make(name, name, '', player);
}
process.exit(0);  // esbuild would stay
