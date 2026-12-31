import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";
import { test } from "node:test";
import vm from "node:vm";
import MagicString from "magic-string";
import { parse } from "svelte/compiler";
import { rewriteDirectives } from "../src/compile/directives.mjs";
import { build } from "../src/compile/index.mjs";
import { readPackage, writePackage } from "../src/compile/package.mjs";
import { check } from "../src/check/index.mjs";
import { hostTypes, readContract } from "../src/contract.mjs";
import { decode, encode } from "../src/preview/png.mjs";
import { parseActions, readKey } from "../src/preview/session.mjs";
import { unknownNames } from "./globals.mjs";
import { app, project } from "./helpers.mjs";

test("a contract keeps types, comments and lengths", () => {
  const c = readContract(`export type Id = string;\nexport interface T { id: Id; n?: number }\nexport interface App {\n  readonly all: Record<string, T>;\n  /** 48 levels */\n  readonly s: Float32Array;\n  go(id: Id, fast?: boolean): void;\n  find(q: string): Promise<T | null>;\n}`);
  assert.deepEqual(c.streams, { s: { length: 48 } });
  assert.equal(c.commands.go.params[1].optional, true);
  assert.equal(c.commands.find.returns.k, "union");
  assert.match(hostTypes(c), /readonly id: Id/);
});
test("data types can extend others", async () => {
  const source = `interface Light extends Thing, Placed { kind: "light"; level: number }
interface Placed { roomId: string; note?: string }
interface Thing { id: string; note: string }
export interface Lamp extends Light { note?: string }
export interface App { readonly lights: Light[]; readonly lamps: Lamp[] }`;
  const { types } = readContract(source);
  assert.deepEqual(types.Light, { k: "object", fields: { id: { k: "string" }, note: { k: "string" }, roomId: { k: "string" }, kind: { k: "literal", value: "light" }, level: { k: "number" } }, optional: ["note"] });
  assert.deepEqual(readContract(source.replace("extends Thing, Placed", "extends Placed, Thing")).types.Light.optional, []);
  assert.deepEqual(types.Lamp.optional, ["note"]);
  assert.throws(() => readContract("export interface A extends B {}\nexport interface B extends A {}\nexport interface App {}"), /line 1: A extends itself/);
  assert.throws(() => readContract("export interface A extends Partial<B> {}\nexport interface B {}\nexport interface App {}"), /line 1: A can only extend other interfaces/);
  assert.throws(() => readContract("export interface A {}\nexport interface App extends A {}"), /line 2: App can't extend/);
  const ui = project({ "App.svelte": `<script lang="ts">
  import { app, type Lamp } from "host";
  const name = (lamp: Lamp) => lamp.roomId + lamp.kind;
</script>
{#each app.lamps as lamp}<p>{name(lamp)} {lamp.nope}</p>{/each}` }, readContract(source));
  const found = await check(ui);
  assert.equal(found.length, 1);
  assert.match(found[0].message, /nope/);
});

test("a contract says what it can't express, with the line", () => {
  assert.throws(() => readContract("export interface T {}"), /no 'export interface App'/);
  assert.throws(() => readContract("export interface App {\n  readonly x: Missing;\n}"), /Missing/);
  assert.throws(() => readContract("export class X {}\nexport interface App {}"), /line 1/);
});
test("packages read back exactly", () => {
  const { bytes, id } = writePackage({ name: "x" }, [{ path: "web/a.js", bytes: "é😀" }, { path: "assets/b.png", bytes: Buffer.from([0, 255, 1]) }]);
  const { header, files } = readPackage(bytes);
  assert.equal(header.name, "x");
  assert.equal(files.get("web/a.js").toString(), "é😀");
  assert.deepEqual([...files.get("assets/b.png")], [0, 255, 1]);
  assert.match(id, /^[0-9a-f]{12}$/);
});
test("pictures read back exactly", () => {
  const data = Buffer.from(Array.from({ length: 7 * 5 * 4 }, (_, i) => (i % 4 === 3 ? 255 : (i * 37) % 256)));
  assert.deepEqual(decode(encode({ width: 7, height: 5, data })), { width: 7, height: 5, data });
});
test("directives become attributes for the engine", () => {
  const rewrite = (source) => { const text = new MagicString(source); rewriteDirectives(text, parse(source, { modern: true })); return text.toString(); };
  assert.equal(rewrite(`<input type="radio" value="a" bind:group={pick} />`), `<input type="radio" value="a" checked={pick === "a"} dia-bind:checked={(on) => { if (on) pick = "a"; }} />`);
  assert.equal(rewrite(`<input type="checkbox" value={n} bind:group={all} />`), "<input type=\"checkbox\" value={n} checked={all.includes(n)} dia-bind:checked={(on) => { all = on ? [...all, n] : all.filter((v) => v !== n); }} />");
  assert.equal(rewrite("<input bind:value={name} />"), "<input dia-bind:value={() => [() => name, (v) => { name = v; }]} />");
  assert.equal(rewrite("<input type=\"checkbox\" bind:checked={on} />"), "<input type=\"checkbox\" checked={on} dia-bind:checked={(v) => { on = v; }} />");
  assert.equal(rewrite("<select bind:value={city}><option value={x}>a</option></select>"), "<select dia-select={() => [() => city, (v) => { city = v; }]}><option dia-value={() => x}>a</option></select>");
  assert.equal(rewrite("<select value={city}><option value=\"x\">a</option></select>"), "<select dia-select={() => [() => city]}><option value=\"x\">a</option></select>");
  assert.equal(rewrite("<p transition:fly={{ y: 8 }}>x</p>"), "<p dia-transition:both={() => [fly, { y: 8 }]}>x</p>");
});
test("the engine has every name its scripts use", async () => {
  const { bytes } = await build(project(app(
    `<svelte:window onkeydown={() => n++} /><button bind:this={button} onclick={() => found = $state.snapshot(app.items)}>{n} {map.size}</button>
     <input bind:value={text}>{#each app.items as item (item.id)}<p animate:flip transition:fly={{ y: 20 }}>{item.title} {spring.current}</p>{/each}`,
    `import { app } from "host"; import { flip } from "svelte/animate"; import { fly } from "svelte/transition"; import { Spring } from "svelte/motion"; import { SvelteMap } from "svelte/reactivity";
     let n = $state(0), text = $state(""), button = $state<HTMLElement>(), found = $state<unknown>(); const map = new SvelteMap<string, number>(), spring = new Spring(0);`)));
  const engine = path.resolve(import.meta.dirname, "../engine"), known = new Set(vm.runInNewContext("Object.getOwnPropertyNames(globalThis)"));
  for (const file of fs.readdirSync(engine)) for (const [, name] of fs.readFileSync(path.join(engine, file), "utf8").matchAll(/globalThis\.(\w+) (?=[^;]*=)/g)) known.add(name);
  // Svelte's half for browsers uses these, and never runs in the engine. Look before adding one: is that true for it, too?
  for (const name of ["Comment", "Element", "HTMLElement", "HTMLFormElement", "HTMLMediaElement", "document", "window"]) known.add(name);
  assert.deepEqual(unknownNames(readPackage(Buffer.from(bytes)).files.get("engine/ui.js").toString()).filter((name) => !known.has(name)), []);
});
test("elements and events in the engine have everything the types promise", () => {
  const read = (file) => fs.readFileSync(path.resolve(import.meta.dirname, "..", file), "utf8");
  const types = read("types/dom.d.ts").replace(/\/\*[^]*?\*\/|\/\/.*/g, ""), elements = read("engine/tree.js"), events = read("engine/events.js");
  const missing = [];
  for (const [, name, body] of types.matchAll(/interface (\w*Element|\w*Event|ModifierKeys)\b[^{]*\{([^]*?)\n?\}\n/g)) for (const member of body.split(/;|\n/)) {
    const [, fixed, what, call] = /^\s*(readonly )?(\w+)\??(\()?/.exec(member) ?? [];
    if (!what) continue;
    const there = name.endsWith("Element")
      ? call ? new RegExp(`^  ${what}\\(`, "m").test(elements) : elements.includes(`get ${what}()`) && (fixed || elements.includes(`set ${what}(`))
      : new RegExp(`\\b${what}\\b`).test(events);
    if (!there) missing.push(`${name}.${what}`);
  }
  assert.deepEqual(missing, []);
});
test("actions", () => {
  assert.deepEqual(parseActions(`click .play; type ".search input" deep blue; click "Add; now"; click 'Next song'; drag .seek 0.7; drag ".a" ".b c"; set playing false; key Control+a`), [
    ["click", ".play", ""], ["type", '".search input"', "deep blue"], ["click", '"Add; now"', ""], ["click", '"Next song"', ""], ["drag", ".seek", "0.7"], ["drag", '".a"', '".b c"'], ["set", "playing", "false"], ["key", "Control+a", ""]]);
  assert.deepEqual(parseActions(`hover .people .person; scroll .side .list 400; scroll "Queue" -100; set title "a b"; drag "Fix it" "Done"; drag .card to .lane`), [
    ["hover", ".people .person", ""], ["scroll", ".side .list", "400"], ["scroll", '"Queue"', "-100"], ["set", "title", "a b"], ["drag", '"Fix it"', '"Done"'], ["drag", ".card", "to .lane"]]);
  assert.deepEqual(parseActions(`hold .card .lane; drop`), [["hold", ".card", ".lane"], ["drop", "", ""]]);
  assert.throws(() => parseActions('click "Add" now'), /nothing can follow/);
  assert.throws(() => parseActions("click"), /needs a target/);
  assert.deepEqual(parseActions("key Ctrl + F; wait 300 ms; wait 20"), [["key", "Ctrl + F", ""], ["wait", "300", ""], ["wait", "20", ""]]);
  assert.throws(() => parseActions("drop .lane"), /nothing can follow/);
  assert.throws(() => parseActions("wait a second"), /how many milliseconds/);
  const keys = { a: "a", " ": " ", Space: " ", esc: "Escape", return: "Enter", Left: "ArrowLeft", arrowdown: "ArrowDown", "é": "é", f12: "F12", "+": "+", "Ctrl+f": "ctrl+f", "Shift+Tab": "shift+Tab", "Alt++": "alt++", "Ctrl + Shift + Up": "ctrl+shift+ArrowUp" };
  for (const [written, meant] of Object.entries(keys)) {
    const [[, target]] = parseActions(`key "${written}"`), { key, mods } = readKey(target);
    assert.equal([...mods, key].join("+"), meant, written);
  }
  assert.throws(() => readKey("Play"), /no key is called "Play"/);
  assert.throws(() => readKey("Crtl+S"), /"crtl" can't be held/);
});
