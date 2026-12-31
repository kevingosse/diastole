// Puts the agent's tools into one folder that works on any computer with the same system, without an installed Node.js. An
// app can bring it along, or offer it as a download. Needs a finished build.
//
//   node kit/pack.mjs [folder]      build/kit if none is given
import { execFileSync } from "node:child_process";
import fs from "node:fs";
import path from "node:path";

const kit = import.meta.dirname, bin = path.join(kit, "../build/bin"), out = path.resolve(process.argv[2] ?? path.join(kit, "../build/kit"));

const windows = process.platform === "win32", start = windows ? "diastole.exe" : "diastole";
const programs = windows ? ["diastole-preview.exe", "diastole.dll", "diastole_core.dll", "diastole_engine.dll"] : ["diastole-preview"];
const parts = [
  ...["src", "engine", "web", "types", "GUIDE.md", "package.json"].map((name) => [path.join(kit, name), name]),
  ...programs.map((name) => [path.join(bin, name), `bin/${name}`]),
  windows ? [path.join(bin, "dia-launcher.exe"), start] : [path.join(kit, "launcher/diastole.sh"), start],
  [process.execPath, windows ? "node.exe" : "node"],
  ...fs.readdirSync(path.join(kit, "node_modules")).filter((name) => !name.startsWith(".")).map((name) => [path.join(kit, "node_modules", name), `node_modules/${name}`]),
];
// Whoever passes the folder on passes these on, too. The npm packages have theirs inside.
const root = path.join(kit, ".."), linked = windows ? ["blood", "quickjs", "webview2"].map((name) => [path.join(root, "toolchain", name), name]) : [];
for (const [folder, name] of [[root, "diastole"], ...linked]) {
  const file = ["LICENSE", "LICENSE.txt"].map((f) => path.join(folder, f)).find((f) => fs.existsSync(f));
  parts.push([file ?? path.join(folder, "LICENSE"), `licences/${name}.txt`]);
}
parts.push([path.join(root, "THIRD-PARTY-NOTICES.md"), "licences/notices.md"]);
const missing = parts.filter(([from]) => !fs.existsSync(from));
if (missing.length) throw new Error(`not built yet: ${missing.map(([from]) => from).join(", ")}`);

// Homebrew's Node.js, for example, is spread over many files. The one from nodejs.org is a single program.
if (process.platform === "darwin") {
  const own = execFileSync("otool", ["-L", process.execPath], { encoding: "utf8" }).split("\n").slice(1).map((line) => line.trim().split(" ")[0]).filter((file) => file && !/^\/(usr\/lib|System)\//.test(file));
  if (own.length) throw new Error(`${process.execPath} only works together with ${own[0]}. Run this with the Node.js from nodejs.org`);
}

// fs.cpSync writes to a wrong place if there are letters like é in the path.
function copy(from, to) {
  const s = fs.lstatSync(from);
  if (s.isSymbolicLink()) return fs.symlinkSync(fs.readlinkSync(from), to);
  if (!s.isDirectory()) return fs.copyFileSync(from, to);
  fs.mkdirSync(to, { recursive: true });
  for (const name of fs.readdirSync(from)) copy(path.join(from, name), path.join(to, name));
}

// Only replaces what it made itself, and in one step: while somebody uses the old kit, that one stays complete.
const old = fs.existsSync(out), fresh = `${out}.new`, aside = `${out}.old`;
if (old && fs.readdirSync(out).length && !fs.existsSync(path.join(out, start))) throw new Error(`${out} has other things in it`);
for (const folder of [fresh, aside]) fs.rmSync(folder, { recursive: true, force: true });
for (const [from, to] of parts) {
  fs.mkdirSync(path.dirname(path.join(fresh, to)), { recursive: true });
  copy(from, path.join(fresh, to));
}
if (!windows) for (const name of [start, "node"]) fs.chmodSync(path.join(fresh, name), 0o755);
try {
  if (old) fs.renameSync(out, aside);
} catch {
  fs.rmSync(fresh, { recursive: true, force: true });
  throw new Error(`${out} is in use`);
}
fs.renameSync(fresh, out);
fs.rmSync(aside, { recursive: true, force: true });

// Node.js itself: archives from nodejs.org have the text next to the program, installers leave it out.
const beside = ["LICENSE", "../LICENSE"].map((name) => path.join(path.dirname(process.execPath), name)).find((file) => fs.existsSync(file) && fs.readFileSync(file, "utf8").startsWith("Node.js"));
const licence = beside ? fs.readFileSync(beside) : await fetch(`https://raw.githubusercontent.com/nodejs/node/${process.version}/LICENSE`).then((answer) => (answer.ok ? answer.text() : undefined), () => undefined);
if (licence) fs.writeFileSync(path.join(out, "licences/node.txt"), licence);
else console.warn(`Couldn't get the licence of Node.js ${process.version}. Put it into licences/node.txt before you pass the folder on.`);

const size = (file) => { const s = fs.lstatSync(file); return s.isDirectory() ? fs.readdirSync(file).reduce((sum, name) => sum + size(path.join(file, name)), 0) : s.size; };
console.log(`${out}: ${Math.round(size(out) / 1e6)} MB, start it with ${start}`);
