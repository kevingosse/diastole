// Finds a UI's files: App.svelte, everything it imports, and the contract of the app it belongs to.
import fs from "node:fs";
import path from "node:path";
import { readContract } from "./contract.mjs";

export class ProjectError extends Error {}

/** What an import may mean: Svelte's own documentation writes ./state.svelte.js for state.svelte.ts, others leave the end out. */
export const spellings = (target) => [target, `${target}.ts`, `${target}.svelte.ts`, ...(target.endsWith(".js") ? [target.replace(/js$/, "ts")] : [])];

/** @returns {{ root: string, files: { name: string, text: string }[], assets: string[], contract: object, name: string }} */
export function openProject(where = ".", { empty = false } = {}) {
  let root = path.resolve(where);
  if (root.endsWith(".svelte")) root = path.dirname(root);
  const entry = path.join(root, "App.svelte");
  if (empty && !fs.existsSync(entry)) return { root, files: [], assets: [], contract: findContract(root), name: path.basename(root) };
  if (!fs.existsSync(entry)) throw new ProjectError(`there is no App.svelte in ${root}`);
  const files = [], assets = [], seen = new Set();
  const add = (file) => {
    if (seen.has(file)) return;
    seen.add(file);
    const name = path.relative(root, file).replaceAll("\\", "/");
    if (!/\.(svelte|ts)$/.test(file)) return assets.push(name);
    const text = fs.readFileSync(file, "utf8").replaceAll("\r\n", "\n");
    files.push({ name, text });
    for (const [, target] of text.matchAll(/(?:from|import)\s*["'](\.[^"']+)["']/g)) {
      const found = spellings(target).map((t) => path.resolve(path.dirname(file), t)).find((f) => fs.existsSync(f) && fs.statSync(f).isFile());
      if (found) add(found); // a missing file is reported by the type checker, with its line
    }
  };
  add(entry);
  return { root, files, assets, contract: findContract(root), name: path.basename(root) };
}

function findContract(root) {
  const ready = findUp(root, ".diastole/contract.json"), source = findUp(root, "app.host.ts");
  // The nearest one counts. A pulled contract is what the running app really offers.
  if (ready && (!source || path.dirname(path.dirname(ready)).length >= path.dirname(source).length)) return JSON.parse(fs.readFileSync(ready, "utf8"));
  if (source) return readContract(fs.readFileSync(source, "utf8"));
  throw new ProjectError("no contract found. Run `diastole pull` while the app is running, or put app.host.ts next to the UI or above it");
}

/** Data to preview with: what the running app had at the last `diastole pull`, or app.data.json next to the contract. */
export function sampleData(project) {
  const file = findUp(project.root, ".diastole/data.json") ?? findUp(project.root, "app.data.json");
  if (!file) throw new ProjectError("no sample data found. Run `diastole pull` while the app is running, or write app.data.json: one field per data member");
  return JSON.parse(fs.readFileSync(file, "utf8"));
}

/** The nearest file with this name, here or in a folder above. */
export function findUp(folder, name) {
  for (let at = path.resolve(folder); ; at = path.dirname(at)) {
    const file = path.join(at, name);
    if (fs.existsSync(file)) return file;
    if (at === path.dirname(at)) return null;
  }
}
