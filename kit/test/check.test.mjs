import assert from "node:assert/strict";
import { after, test } from "node:test";
import { closeTypeChecker } from "../src/check/types.mjs";
import { build } from "../src/compile/index.mjs";
import { app, problems, project } from "./helpers.mjs";

after(closeTypeChecker);
const codes = async (files) => (await problems(files)).map((p) => `${p.code}:${p.line}`);
/** One mistake, and what the message has to say about it. */
const finds = (name, files, code, ...words) => test(name, async () => {
  const found = (await problems(files)).filter((p) => p.level === "error" || code.startsWith("W_"));
  const hit = found.find((p) => p.code === code);
  assert.ok(hit, `expected ${code}, got ${JSON.stringify(found, null, 1)}`);
  for (const word of words) assert.ok(`${hit.message} ${hit.fix}`.includes(word), `'${word}' missing in: ${hit.message} | ${hit.fix}`);
  assert.equal(found.length, 1, `only one problem expected, got ${JSON.stringify(found, null, 1)}`);
});

test("a correct UI has no problems", async () => {
  assert.deepEqual(await problems({
    ...app(`<div class="list" bind:clientHeight={h} style:--n={h}>{#each shown as item, i (item.id)}<Row {item} onpick={() => app.toggle(item.id)} --i={i} />{/each}</div>
<input bind:value={find} bind:this={box} onkeydown={(e) => e.key === "Enter" && app.add(find)} />
<canvas {@attach paint((g, t, w, h) => { g.fillRect(0, 0, w * app.levels[0], h + t); }, () => app.mode === "dark")}></canvas>
<svelte:window onkeydown={(e) => { if (isMac ? e.metaKey : e.ctrlKey) box?.focus(); }} />`,
      `import { app, type Item } from "host"; import { isMac, paint } from "ui"; import Row from "./Row.svelte"; import { short } from "./text";
let find = $state(""), h = $state(0), box = $state<HTMLInputElement>();
const shown = $derived(app.items.toSorted((a: Item, b: Item) => a.title.localeCompare(b.title)).filter((i) => short(i.title).includes(find)));`,
      `.list { display: grid; grid-template-columns: repeat(auto-fill, minmax(120px, 1fr)); height: calc(var(--n) * 1px); background: linear-gradient(in oklch, red, color-mix(in oklab, blue 20%, transparent)); &:hover { gap: 4px } }
canvas { mask: linear-gradient(#000, transparent); transition: translate .3s linear(0, .5 20%, 1); container: x / inline-size; }`),
    "Row.svelte": `<script lang="ts">\nimport type { Item } from "host"; import { fly } from "svelte/transition";\nlet { item, onpick }: { item: Item; onpick: () => void } = $props();\n</script>\n<button class={["row", { done: item.done }]} onclick={onpick} in:fly={{ y: 10 }}>{item.title}</button>\n<style>\n.row { opacity: calc(1 - var(--i) * .1); }\n.done { color: gray; }\n</style>`,
    "text.ts": `export const short = (text: string): string => text.slice(0, 20).toLowerCase();`,
  }), []);
});

test("everything the guide names can be written", async () => {
  const files = app(`{#snippet label(text: string)}<b>{text}</b>{/snippet}
<svelte:window onkeydown={(e) => { if (e.key === "Escape") open = false; }} bind:innerWidth={wide} bind:innerHeight={high} />
<div class={["list", { open }]} style:--x={top} bind:this={box} bind:scrollTop={top} bind:scrollLeft={left} bind:clientWidth={w} bind:clientHeight={h} bind:offsetWidth={ow} bind:offsetHeight={oh} bind:contentRect={rect}>
  {#each app.items as item (item.id)}<p animate:flip={{ duration: 200 }} in:fade out:fly={{ y: 8 }}>{item.title}</p>{:else}{@render label("nothing")}{/each}
</div>
{#key top}<span transition:slide>{wide + high + left + w + h + ow + oh} {rect?.width}</span>{/key}
<input bind:value={text} /><input type="number" bind:value={() => amount, (v) => (amount = v ?? 0)} /><input type="checkbox" bind:checked={open} /><textarea bind:value={text}></textarea>
{#each ["a", "b"] as v (v)}<input type="radio" value={v} bind:group={one} /><input type="checkbox" value={v} bind:group={many} />{/each}
<select bind:value={one}><option value="a">A</option><option value="b">B</option></select>
<button onclick={() => { size.target = 40; pull.set(2); box?.scrollTo({ top: 0, behavior: "smooth" }); box?.scrollIntoView({ block: "nearest", inline: "center" }); }}>{size.current} {pull.current} {double}</button>`,
    `import { app } from "host"; import { flip } from "svelte/animate"; import { fade, fly, slide } from "svelte/transition"; import { Spring, Tween } from "svelte/motion";
let top = $state(0), left = $state(0), w = $state(0), h = $state(0), ow = $state(0), oh = $state(0), wide = $state(0), high = $state(0), amount = $state(0);
let rect = $state<{ width: number; height: number }>(), box = $state<HTMLElement>(), open = $state(false), text = $state(""), one = $state("a"), many = $state<string[]>([]);
const size = new Tween(0), pull = new Spring(0), double = $derived.by(() => top * 2);
$effect(() => { if (open) text = \`\${many.length}\`; });`,
    `@property --turn { syntax: "<angle>"; inherits: false; initial-value: 0deg; }
@keyframes spin { to { --turn: 1turn; } }
.list { display: grid; grid-template: "a b" auto "c b" 1fr / minmax(0, 1fr) 80px; overflow: auto; overscroll-behavior: contain; animation: spin 2s linear infinite; background: conic-gradient(from var(--turn), red, blue); transform-style: preserve-3d; perspective: 400px;
  &.open { scroll-behavior: smooth; } &:has(p) { translate: calc(sin(30deg) * 4px) 0; }
  @starting-style { opacity: 0; } @container (width > 300px) { gap: 4px; } @media (prefers-color-scheme: dark) { color: oklch(0.8 0.1 80); } }
textarea { resize: none; field-sizing: content; } span { -webkit-text-stroke: 1px red; paint-order: stroke fill; }`);
  assert.deepEqual(await problems(files), []);
  const { bytes } = await build(project(files));
  assert.ok(bytes.length > 10000);
});

finds("unknown data", app("{app.itms.length}", `import { app } from "host";`), "E_type", "'itms'", "items");
finds("unknown command", app(`<button onclick={() => app.remove("a")}>x</button>`, `import { app } from "host";`), "E_type", "'remove'", "toggle");
finds("wrong argument", app(`<button onclick={() => app.toggle(3)}>x</button>`, `import { app } from "host";`), "E_type", "number", "string");
finds("writing app data", app(`<button onclick={() => { app.items[0].done = true; }}>x</button>`, `import { app } from "host";`), "E_app_data", "read-only", "toggle");
finds("sorting app data in place", app(`{#each app.items.sort() as i (i.id)}{i.title}{/each}`, `import { app } from "host";`), "E_app_data", "toSorted");
finds("document", app("<p>x</p>", `$effect(() => { document.title = "x"; });`), "E_browser", "'document'", "state");
finds("fetch", app("<p>x</p>", `const load = () => fetch("https://a.b");\nload();`), "E_browser", "network");
finds("querySelector", app(`<p bind:this={p}>x</p>`, `let p = $state<HTMLElement>();\n$effect(() => { p?.querySelector("b"); });`), "E_browser", "bind:this");
finds("what an element is called", app(`<svelte:window onkeydown={(e) => { if ((e.target as HTMLElement).tagName !== "INPUT") n++; }} /><p>{n}</p>`, `let n = $state(0);`), "E_browser", "stopPropagation");
finds("a tooltip in SVG", app(`<svg viewBox="0 0 9 9"><g title="no"><title>yes</title><path d="M0 0h9" /></g></svg><p title="yes">x</p>`), "E_attribute", "<title>");
finds("unknown attribute", app(`<button onclik={() => {}}>x</button>`), "E_attribute", "onclick");
finds("old event syntax", app(`<button on:click={() => {}}>x</button>`), "E_event", "onclick");
finds("html", app(`{@html "<b>x</b>"}`), "E_html", "markup");
finds("action", app(`<p use:thing>x</p>`, `const thing = (_: HTMLElement) => {};`), "E_action", "@attach");
finds("network in CSS", app(`<p class="a">x</p>`, "", `.a { background: url(https://x.y/z.png); }`), "E_css_value", "network");
finds("unknown property", app(`<p class="a">x</p>`, "", `.a { colr: red; }`), "E_css_property", "color");
finds("float", app(`<p class="a">x</p>`, "", `.a { float: left; }`), "E_css_property", "flex");
finds("list markers", app(`<ul class="a"><li>x</li></ul>`, "", `.a { list-style: disc; }`), "E_css_value", "li::before");
finds("a resizable field", app(`<textarea class="a"></textarea>`, "", `.a { resize: vertical; }`), "E_css_value", "field-sizing");
finds("scroll snapping", app(`<p class="a">x</p>`, "", `.a { scroll-snap-type: x mandatory; }`), "E_css_property", "scrollIntoView");
finds("a number without unit", app(`<p class="a">x</p>`, "", `.a { width: 10; }`), "E_css_value", "10px");
finds("a variable nobody sets", app(`<p class="a">x</p>`, "", `.a { --accent: red; color: var(--acent); }`), "E_css_variable", "--accent");
finds("missing keyframes", app(`<p class="a">x</p>`, "", `.a { animation: spin 1s infinite; }`), "E_css_animation", "spin");
finds("a wrong property in a style attribute", app(`<p style="left: 0; widht: {n}px">x</p>`, "let n = $state(0);"), "E_css_property", "'widht'", "'width'");
finds("a wrong style: directive", app(`<p style:colour="red">x</p>`), "E_css_property", "'color'");
finds("a wrong value in an expression", app(`<p style="position: {on ? "stiky" : "static"}">x</p>`, "let on = $state(true);"), "E_css_value", "stiky", "sticky");
finds("a number without unit in the markup", app("<p style:width={20}>x</p>"), "E_css_value", "20px");
finds("a wrong value with an expression in it", app("<p style={`left: ${n}deg`}>x</p>", "let n = $state(0);"), "E_css_value", "left: '{...}deg'");
finds("a variable nobody sets, in the markup", app(`<p style="--accent: red; color: var(--acent)">x</p>`), "E_css_variable", "--accent");
finds("keyframes that the markup can't find", app(`<p style:animation="spin 1s">x</p>`, "", "@keyframes spin { to { rotate: 1turn; } }"), "E_css_animation", "-global-spin");
finds("a shortcut that only works on Windows", app(`<svelte:window onkeydown={({ ctrlKey, key }) => { if (ctrlKey && key === "f") n++; }} />{n}`, "let n = $state(0);"), "W_ctrl_key", "Cmd", "isMac");
finds("a font that only Windows has", app(`<p class="a">x</p>`, "", `.a { font-family: Bahnschrift, "Segoe UI"; }`), "W_font_fallback", '"Segoe UI"', "system-ui");
finds("a class without a rule", app(`<p class="titel">x</p><p class="title">x</p>`, "", `.title { color: red; }`), "W_class_without_rule", "title");
finds("an unknown package", app("<p>x</p>", `import _ from "lodash";\nconsole.log(_);`), "E_import", "svelte/motion");
finds("a file outside of the UI", app("<p>{far}</p>", `import { far } from "../far";`), "E_import", "outside of this UI", "Move the file");
finds("a picker that doesn't exist", app(`<input type="date">`), "E_attribute", "date", "no picker");
finds("a missing file", app("<Gone />", `import Gone from "./Gone.svelte";`), "E_import", "./Gone.svelte");

test("styles in the markup that are right", async () => {
  assert.deepEqual(await problems({
    ...app(`<main style="--a: 1px; {on ? 'color: red' : ''}">
<p style="width: {n}px; height: calc({n} * 1px); color: {on ? "red" : "blue"} !important; {css}; translate: {n}px {n}%; margin: 0 {on ? "auto" : 0}">x</p>
<p style="{css}">x</p><p style={css}>x</p><p style={on ? "position: absolute; left: 0" : undefined}>x</p><p style="">x</p>
<p style="position: {on ? "static" : "sticky"}; display: {on ? "flex" : "none"}; font-family: {word}; animation: {word} 1s, turn 2s; background: rgb({n} {n} {n} / 0.4)">x</p>
<p style="font-family: &quot;Segoe UI&quot;, system-ui; color: var(--a{n}, red); --b{n}: 1px; {word}: red; background-image: linear-gradient({n}deg, {word}, {word} {n}%), linear-gradient(red, {word})">x</p>
<p style:width="{n}px" style:color style:--n={n} style:opacity={0.5} style:z-index={3} style:height={on ? "1px" : 0} style:display={on ? "none" : null} style:left|important={\`\${n}px\`} style:right={n + "px"}>x</p>
<p style={[on && "color: red", "left: 0"].filter(Boolean).join(";")}>x</p><svelte:element this={on ? "b" : "i"} style="flex: {n} 1 0">x</svelte:element><Turning />
</main>`, `import Turning from "./Turning.svelte"; let on = $state(true), n = $state(0), color = $state("red"), word = $state("red"), css = $state("color: red");`),
    "Turning.svelte": `<b class="a">x</b>\n<style>\n@keyframes -global-turn { to { rotate: 1turn; } }\n.a { animation: turn 1s; }\n</style>`,
  }), []);
});
test("a syntax error doesn't hide problems in other files", async () => {
  const found = await codes({ ...app("<div><p>x</div>"), "Other.svelte": `<p class="a">x</p>\n<style>\n.a { colr: red; }\n</style>` });
  assert.ok(found.some((c) => c.startsWith("E_css_property")) && found.length >= 2, found.join(" "));
});
test("the same mistake on many lines is reported once", async () => {
  const found = await problems(app(`<p class="a">x</p>`, "", `.a { colr: red; }\n.a { colr: blue; }\n.a { colr: green; }`));
  assert.equal(found.length, 1);
  assert.deepEqual(found[0].also, [7, 8]);
});
