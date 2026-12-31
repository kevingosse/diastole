// UIs that really run, in the preview program.
import assert from "node:assert/strict";
import { test } from "node:test";
import { kitValues } from "../../engine/core/css/fixtures/kit_values.mjs";
import { app, DATA, run, text } from "./helpers.mjs";

const FORM = (extra = "") => ({
  ...app(`<button class="more" onclick={() => { count++; list.push(count); when = new Date(5000 * count); seen.add("k" + count); }}>+</button>
<output>{count} {list.join()} {deep.a.b} {when.getTime()} {[...seen].join()} {raw.length} ${extra}</output>
<input class="free" /><input class="bound" bind:value={deep.a.b} />
<div class="scroll"><p>tall</p></div>
{#each app.items as item (item.id)}<Row {item} />{/each}`,
  `import { app } from "host"; import { SvelteSet } from "svelte/reactivity"; import Row from "./Row.svelte";
let count = $state(0); let list = $state<number[]>([]); let deep = $state({ a: { b: "x" } }); let when = $state.raw(new Date(0)); const seen = new SvelteSet<string>(); let raw = $state.raw([1, 2]);`,
  `.scroll { height: 50px; overflow: auto; } p { height: 500px; }`),
  "Row.svelte": `<script lang="ts">\nimport type { Item } from "host"; let { item }: { item: Item } = $props(); let open = $state(false);\n</script>\n<button class={["row", item.id]} onclick={() => { open = !open; }}>{item.title} {open ? "open" : "closed"}</button>`,
});

test("the view's state survives a replacement", async () => {
  const state = await run(FORM(), async (s) => {
    await s.act('click .more; click .more; type .free hello; type .bound typed; click .b; scroll .scroll 120');
    assert.equal(await text(s, "output"), "2 1,2 typed 10000 k1,k2 2");
    return s.page("keep()");
  });
  await run(FORM("new"), async (s) => {
    assert.equal(await text(s, "output"), "2 1,2 typed 10000 2 new", "SvelteSet isn't $state: it starts fresh");
    assert.equal(await s.evaluate(`document.querySelector(".free").value`), "hello");
    assert.equal(await s.evaluate(`document.querySelector(".scroll").scrollTop`), 120);
    assert.equal(await text(s, ".a"), "Alpha closed");
    assert.equal(await text(s, ".b"), "Beta open");
    await s.act("click .more");
    assert.equal(await text(s, "output"), "3 1,2,3 typed 15000 k3 2 new", "kept state stays reactive");
  }, { state });
});

test("state that no longer fits starts fresh, the rest is kept", async () => {
  const ui = (init, type) => app(`<button onclick={() => { a = 7 as never; b = "seven"; }}>go</button><output>{JSON.stringify(a)} {b}</output>`, `let a = $state<${type}>(${init}); let b = $state("");`);
  const state = await run(ui("1", "number"), async (s) => { await s.act("click button"); return s.page("keep()"); });
  for (const [init, type, expected] of [["1", "number", "7"], ['"text"', "string", '"text"'], ["[]", "number[]", "[]"], ["{ x: 1 }", "{ x: number }", '{"x":1}'], ["null", "number | null", "7"]]) {
    await run(ui(init, type), async (s) => {
      assert.equal(await text(s, "output"), `${expected} seven`);
      const notes = await s.collect();
      assert.equal(notes.some((n) => n.includes("not kept") && n.includes("App: a")), !["7"].includes(expected), notes.join());
    }, { state });
  }
});

test("commands change data, and only what changed is redrawn", async () => {
  const ui = app(`{#each app.items as item (item.id)}<button class={item.id} onclick={() => app.toggle(item.id)}>{note(item.id)}{item.title} {item.done}</button>{/each}
<button class="add" onclick={() => app.add("Delta")}>add</button><output>{draws.join()}</output>`,
  `import { app } from "host"; import { untrack } from "svelte"; let draws = $state.raw<string[]>([]);
const note = (id: string) => { untrack(() => queueMicrotask(() => { draws = [...draws, id]; })); return ""; };`);
  await run(ui, async (s) => {
    assert.equal(await text(s, "output"), "a,b,c");
    await s.act("click .a; click .add");
    assert.equal(await text(s, ".a"), "Alpha true");
    assert.equal(await text(s, "output"), "a,b,c,n3", "rows that didn't change aren't touched");
    assert.deepEqual((await s.collect()).filter((n) => n.startsWith("the UI called")), ['the UI called toggle("a"), add("Delta")']);
  });
});

test("commands with answers, and answers that are errors", async () => {
  const ui = app(`<button class="ok" onclick={() => go("Al")}>ok</button><button class="bad" onclick={() => go("boom")}>bad</button><output>{out}</output>`,
    `import { app } from "host"; let out = $state("");\nasync function go(t: string) { try { out = (await app.search(t)).map((i) => i.title).join(); } catch (e) { out = (e as Error).message; } }`);
  await run(ui, async (s) => {
    await s.act("click .ok; wait 60");
    assert.equal(await text(s, "output"), "Alpha");
    await s.act("click .bad; wait 60");
    assert.equal(await text(s, "output"), "search is broken");
  });
});

test("a UI that fails says where", async () => {
  await assert.rejects(run(app(`{app.items[9].title}`, `import { app } from "host";`), () => {}), /reading 'title'|evaluating '.*title'/);
  await assert.rejects(run(app(`<p>x</p>`, `$effect(() => { throw new Error("from an effect"); });`), () => {}), /from an effect/);
  await run(app(`<button onclick={() => { throw new Error("from a click"); }}>x</button>`), async (s) => {
    await s.act("click button");
    assert.match((await s.collect()).join("\n"), /from a click\n\s+at App\.svelte:4:/);
  });
});

test("the clock: CSS, Svelte and canvas motion all follow it exactly", async () => {
  const ui = app(`<button onclick={() => { on = true; x.target = 100; }}>go</button>
<div class:on></div>{#if on}<p transition:fade={{ duration: 200, easing: linear }}>in</p>{/if}<output>{x.current.toFixed(0)}</output><canvas {@attach paint((_, t) => { at = t; })}></canvas><i>{at.toFixed(3)}</i>`,
    `import { Tween } from "svelte/motion"; import { fade } from "svelte/transition"; import { linear } from "svelte/easing"; import { paint } from "ui"; let on = $state(false), at = $state(0); const x = new Tween(0, { duration: 200, easing: linear });`,
    `div { width: 0; height: 9px; transition: width 200ms linear; } .on { width: 200px; }`);
  await run(ui, async (s) => {
    await s.act("click button");
    await s.advance(100);
    const [width, opacity, tween] = await s.evaluate(`[document.querySelector("div").offsetWidth, +getComputedStyle(document.querySelector("p")).opacity, +document.querySelector("output").innerText]`);
    assert.ok(Math.abs(width - 100) < 18 && Math.abs(opacity - 0.5) < 0.09 && Math.abs(tween - 50) < 9, `${width} ${opacity} ${tween}`);
    const before = Number(await text(s, "i"));
    await s.advance(1000);
    assert.ok(Math.abs(Number(await text(s, "i")) - before - 1) < 0.02);
    assert.deepEqual(await s.evaluate(`[document.querySelector("div").offsetWidth, getComputedStyle(document.querySelector("p")).opacity]`), [200, "1"]);
  });
});

test("actions say what they really hit", async () => {
  const ui = app(`<button class="under" onclick={() => n++}>{n}</button><div class="over"></div>`, `let n = $state(0);`, `.under { position: absolute; inset: 20px auto auto 20px; } .over { position: absolute; inset: 0; }`);
  await run(ui, async (s) => {
    await s.act("click .under");
    assert.match((await s.collect()).join(), /PROBLEM: click \.under lands on <div\.over>, which covers <button\.under>/);
    assert.equal(await text(s, ".under"), "0");
    await assert.rejects(s.act("click .undr"), /nothing matches \.undr/);
    await assert.rejects(s.act("click 'Under it'"), (error) => /nothing matches "Under it"/.test(error.message) && /texts on the page: "0"/.test(error.hint ?? error.message));
    await assert.rejects(s.act("poke .under"), /not an action/);
  });
});

test("dragging", async () => {
  const ui = app(`<div class="bar" onpointerdown={(e) => { e.currentTarget.setPointerCapture(e.pointerId); down = true; }} onpointermove={(e) => { if (down) v = (e.clientX - e.currentTarget.getBoundingClientRect().left) / 200; }} onpointerup={() => { down = false; }}></div><div class="end"></div><output>{v.toFixed(2)}</output>`,
    `let v = $state(0), down = false;`, `.bar { width: 200px; height: 20px; background: red; } .end { width: 100px; height: 20px; background: blue; }`);
  await run(ui, async (s) => {
    await s.act("drag .bar 0.75");
    assert.equal(await text(s, "output"), "0.75");
    await s.act("drag .bar .end");
    assert.equal(await text(s, "output"), "0.25");
  });
});

test("data stays as the app sent it when a UI replaces it", async () => {
  await run(app(`<output>{app.name} {app.mode} {app.items.length}</output>`, `import { app } from "host";`), async (s) => {
    await s.act('set name Other; set items[0].title Omega; set items []');
    assert.equal(await text(s, "output"), "Other dark 0");
    await assert.rejects(s.act("set nothing 1"), /no data called 'nothing'/);
  }, { data: structuredClone(DATA) });
});

// On Windows that's Chromium, on macOS and Linux WebKit. So a UI can't use anything that only one of them has.
test("this system's web view knows all the CSS that the kit allows", async () => {
  const all = (await kitValues()).map(([name, value]) => `${name}: ${value}`);
  assert.ok(all.length > 8000);
  const unknown = await run(app("<p>x</p>"), (s) => s.evaluate(`${JSON.stringify(all)}.filter((line) => !CSS.supports(line.slice(0, line.indexOf(":")), line.slice(line.indexOf(":") + 2)))`));
  // What the compiler translates, and what nobody would write: the list is made by a program.
  assert.deepEqual(unknown.filter((line) => !/^(-webkit-)?(user-select|app-region): |^-webkit-backdrop-filter: |^clip-path: path\(\w+, "a"\)$|^animation: auto (linear|none running)/.test(line)), []);
});
test("what a browser only knows by another name", async () => {
  const ui = app(`<p class="a">x</p><p style="user-select: none">y</p><p style:user-select={"none"}>z</p>`, "", ".a { user-select: none; app-region: drag; -webkit-backdrop-filter: blur(3px); }");
  await run(ui, async (s) => {
    const look = `(() => { const [a, b, c] = document.querySelectorAll("p"), css = (e) => getComputedStyle(e).webkitUserSelect; return [css(a), css(b), css(c), getComputedStyle(a).getPropertyValue("--app-region").trim(), getComputedStyle(a).backdropFilter]; })()`;
    assert.deepEqual(await s.evaluate(look), ["none", "none", "none", "drag", "blur(3px)"]);
  });
});
test("a UI knows whether it runs on macOS", async () => {
  await run(app("<output>{isMac}</output>", 'import { isMac } from "ui";'), async (s) => assert.equal(await text(s, "output"), String(process.platform === "darwin")));
});
