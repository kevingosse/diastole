// Puts the agent's tools into one folder that works on any PC, without an installed Node.js. An app can bring it along, or
// offer it as a download. Needs a finished build.
//
//   node kit/pack.mjs [folder]      build/kit if none is given
import fs from "node:fs";
import path from "node:path";

const kit = import.meta.dirname, bin = path.join(kit, "../build/bin"), out = path.resolve(process.argv[2] ?? path.join(kit, "../build/kit"));

const parts = [
  ...["src", "engine", "web", "types", "GUIDE.md", "package.json"].map((name) => [path.join(kit, name), name]),
  ...["diastole-preview.exe", "diastole.dll", "diastole_engine.dll"].map((name) => [path.join(bin, name), `bin/${name}`]),
  [path.join(bin, "dia-launcher.exe"), "diastole.exe"],
  [process.execPath, "node.exe"],
  ...fs.readdirSync(path.join(kit, "node_modules")).filter((name) => !name.startsWith(".")).map((name) => [path.join(kit, "node_modules", name), `node_modules/${name}`]),
];
const missing = parts.filter(([from]) => !fs.existsSync(from));
if (missing.length) throw new Error(`not built yet: ${missing.map(([from]) => from).join(", ")}`);

// Only replaces what it made itself, and in one step: while somebody uses the old kit, that one stays complete.
const old = fs.existsSync(out), fresh = `${out}.new`, aside = `${out}.old`;
if (old && fs.readdirSync(out).length && !fs.existsSync(path.join(out, "diastole.exe"))) throw new Error(`${out} has other things in it`);
for (const folder of [fresh, aside]) fs.rmSync(folder, { recursive: true, force: true });
for (const [from, to] of parts) fs.cpSync(from, path.join(fresh, to), { recursive: true });
try {
  if (old) fs.renameSync(out, aside);
} catch {
  fs.rmSync(fresh, { recursive: true, force: true });
  throw new Error(`${out} is in use`);
}
fs.renameSync(fresh, out);
fs.rmSync(aside, { recursive: true, force: true });

const size = (file) => { const s = fs.lstatSync(file); return s.isDirectory() ? fs.readdirSync(file).reduce((sum, name) => sum + size(path.join(file, name)), 0) : s.size; };
console.log(`${out}: ${Math.round(size(out) / 1e6)} MB, start it with diastole.exe`);
