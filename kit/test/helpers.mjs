import path from "node:path";
import { check } from "../src/check/index.mjs";
import { build } from "../src/compile/index.mjs";
import { readContract } from "../src/contract.mjs";
import { Session } from "../src/preview/session.mjs";

export const CONTRACT = readContract(`
/** One entry. */
export interface Item { id: string; title: string; done: boolean; tags?: string[] }
export interface App {
  readonly items: Item[];
  readonly name: string;
  readonly mode: "light" | "dark";
  /** Levels. @length 4 */
  readonly levels: Float32Array;
  add(title: string): void;
  toggle(id: string): void;
  search(text: string): Promise<Item[]>;
}`);
export const DATA = { items: [{ id: "a", title: "Alpha", done: false }, { id: "b", title: "Beta", done: true }, { id: "c", title: "Gamma", done: false }], name: "Test", mode: "dark" };
export const MOCK = `export default (app) => ({
  add(title) { app.items.push({ id: "n" + app.items.length, title, done: false }); },
  toggle(id) { const item = app.items.find((i) => i.id === id); if (!item) throw new Error("no such item"); item.done = !item.done; },
  async search(text) { await new Promise((done) => setTimeout(done, 50)); if (text === "boom") throw new Error("search is broken"); return app.items.filter((i) => i.title.includes(text)); },
});`;

/** A project in memory: { "App.svelte": "..." } */
export const project = (files, contract = CONTRACT) => ({ root: path.resolve(import.meta.dirname, "uis/memory"), name: "memory", assets: [], contract, files: Object.entries(files).map(([name, text]) => ({ name, text })) });
export const app = (markup, script = "", style = "") => ({ "App.svelte": `<script lang="ts">\n${script}\n</script>\n${markup}\n${style && `<style>\n${style}\n</style>`}` });
export const problems = (files) => check(project(files));

/** Runs a UI in the real preview. */
export async function run(files, use, options = {}) {
  const session = new Session();
  try {
    await session.open(await build(project(files)), { data: structuredClone(DATA), streams: { levels: [0, 0, 0, 0] }, size: [600, 400], mock: MOCK, ...options });
    return await use(session);
  } finally {
    session.close();
  }
}
/** The visible text of the first match. Reads the page directly. */
export const text = (session, selector) => session.evaluate(`document.querySelector(${JSON.stringify(selector)})?.innerText`);
