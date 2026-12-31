// UIs that really run, in the preview program.
import assert from "node:assert/strict";
import { test } from "node:test";
import { checkValue } from "../src/check/css.mjs";
import { forBrowsers } from "../src/compile/browsers.mjs";
import { kitValues } from "../../engine/core/css/fixtures/kit_values.mjs";
import { listCalls } from "../src/preview/session.mjs";
import { app, DATA, problems, run, text } from "./helpers.mjs";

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

test("a transition that starts over on every frame is as late as in a browser, and shot says so", async () => {
  await run(app(`<i class="none" style:translate="{x}px"></i><i class="out" style:translate="{x}px"></i><i class="ease" style:translate="{x}px"></i><i class="short" style:translate="{x}px"></i>`,
    `let x = $state(0); $effect(() => { const t = setInterval(() => { x = performance.now() * 0.2; }, 5); return () => clearInterval(t); });`,
    `i { position: absolute; left: 0; width: 9px; height: 9px; } .out { transition: translate 0.3s ease-out; } .ease { transition: translate 0.3s; } .short { transition: translate 0.05s linear; }`), async (s) => {
    await s.advance(1000);
    const [none, out, ease] = await s.evaluate(`["none", "out", "ease"].map((c) => document.querySelector("." + c).getBoundingClientRect().x)`);
    assert.ok(none > 190, `it is at ${none}`);
    // Measured in WebView2: 40 and 85 px.
    assert.ok(none - out > 28 && none - out < 48, `ease-out: ${none - out} px behind`);
    assert.ok(none - ease > 70 && none - ease < 98, `ease: ${none - ease} px behind`);
    const late = (await s.page("lint()")).filter((l) => l.kind === "lagging transition");
    assert.deepEqual(late.map((l) => l.what), ["<i.out>", "<i.ease>"]);
    assert.match(late[1].text, /^translate changes on every frame and its transition starts over each time, which keeps it 4\d\d ms behind/);
    assert.match((await s.page(`explain(".out")`)).animations.join(), /^translate starts over on every frame, with 300 ms to go/);
  });
});

test("actions wait for what is still moving, hit exact texts first, and say what's in the way", async () => {
  await run(app(`<button class="menu" aria-label="Open or close" onclick={() => { open = !open; }}>=</button><button class="exact">Open</button>
<aside class={{ open }}><button class="in" onclick={() => app.add("in")}>Inside</button></aside><button class="far">Far</button><div class="arm"></div>
<svg viewBox="0 0 100 100"><path class="ring" d="M10 50a40 40 0 1 0 80 0a40 40 0 1 0 -80 0" /></svg>`,
    `import { app } from "host"; let open = $state(false);`,
    `aside { position: fixed; right: 0; top: 100px; width: 200px; translate: 210px 0; transition: translate 0.28s; } .open { translate: 0 0; } .far { position: fixed; left: 700px; top: 0; }
     .arm { position: absolute; left: 0; top: 200px; width: 50px; height: 50px; pointer-events: none; background: red; } svg { position: absolute; left: 0; top: 270px; width: 100px; height: 100px; } .ring { fill: none; stroke: #000; }`), async (s) => {
    await s.act('click "Open"; click .menu; click "Inside"; click .far; click .ring');
    const notes = await s.collect();
    assert.match(notes[0], /^click <button\.exact> "Open" at/);
    assert.match(notes[2], /^click <button\.in> "Inside" at 4\d\d, 1\d\d, after [23]\d0 ms, when it stood still$/);
    assert.equal(notes[3], 'PROBLEM: click .far can\'t reach <button.far> "Far": it\'s outside of the window, which is 600 x 400');
    assert.match(notes[4], /^PROBLEM: click \.ring goes past <path\.ring> to <svg>/);
    assert.equal(notes[5], 'the UI called add("in")');
    const style = () => s.evaluate('document.querySelector(".arm").outerHTML'), before = await style(), arm = await s.page('explain(".arm")');
    assert.deepEqual([arm.through, arm.covered], [true, null]);
    assert.equal(await style(), before, "explain leaves no trace");
  });
});

test("many calls are listed so that nobody can misread them", () => {
  const calls = (...names) => names.map((m, i) => ({ m, a: [i] }));
  assert.equal(listCalls(calls("a", "b", "b")), "a(0), b(1), b(2)");
  assert.equal(listCalls(calls("a", "a", "a", "a", "a", "b")), "a(0) … a(4) (5 times), b(5)");
  assert.equal(listCalls(calls(..."ababababababab")), "a(0), b(1), a(2), b(3), a(4), b(5), a(6), b(7), a(8), b(9), a(10), b(11), and then 2 more calls of a, b");
});

test("shared state in a .svelte.ts file works, and survives a replacement", async () => {
  // Three ways to write the import: all of them are common.
  const ui = (extra = "") => ({
    ...app(`<button onclick={() => { shared.n++; more(); }}>+</button><output>{shared.n} {other.list.join()} {twice()} ${extra}</output><Part />`,
      `import { other, shared } from "./state.svelte"; import { more, twice } from "./state.svelte.js"; import Part from "./Part.svelte";`),
    "Part.svelte": `<script lang="ts">\nimport { shared } from "./state.svelte.ts";\n</script>\n<p>{shared.n}</p>`,
    "state.svelte.ts": `// What several components need.
export const shared = $state({ n: 1 }), other = $state<{ list: number[] }>({ list: [] });
let hidden = $state(1);
export const more = (): void => { other.list.push(shared.n); hidden *= 2; };
export function twice(): number { return hidden; }`,
  });
  assert.deepEqual(await problems(ui()), []);
  const state = await run(ui(), async (s) => {
    await s.act("click button; click button");
    assert.deepEqual([await text(s, "output"), await text(s, "p")], ["3 2,3 4", "3"]);
    return s.page("keep()");
  });
  await run(ui("new"), async (s) => {
    assert.deepEqual([await text(s, "output"), await text(s, "p")], ["3 2,3 4 new", "3"]);
    await s.act("click button");
    assert.deepEqual([await text(s, "output"), await text(s, "p")], ["4 2,3,4 8 new", "4"], "it stays reactive");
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

test("long waits", async () => {
  const ui = app(`<output>{n}</output><canvas {@attach paint(() => { frames++; })}></canvas><i>{late}</i>`, `import { paint } from "ui"; let n = $state(0), late = $state(0), frames = 0;
$effect(() => { const id = setInterval(() => { n++; late = frames; }, 1000); return () => clearInterval(id); });`);
  await run(ui, async (s) => {
    const began = Date.now();
    await s.act("wait 40500"); // the first second begins with the first frame
    assert.equal(await text(s, "output"), "40");
    assert.ok(Date.now() - began < 20000, `${Date.now() - began} ms`);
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

test("holding a drag", async () => {
  const ui = app(`<div class="a" onpointerdown={(e) => { e.currentTarget.setPointerCapture(e.pointerId); did += "down "; }} onpointermove={(e) => { x = Math.round(e.clientX); }} onpointerup={() => { did += "up"; }}></div><div class="b"></div><output>{did}{x}</output>`,
    `let did = $state(""), x = $state(0);`, `div { width: 100px; height: 20px; }`);
  await run(ui, async (s) => {
    await s.act("hold .a .b");
    assert.equal(await text(s, "output"), "down 50");
    await s.act("drop");
    assert.equal(await text(s, "output"), "down up50");
    await assert.rejects(s.act("drop"), /nothing is held/);
  });
});

test("a picture shows the result, and nothing is said about what is still on its way", async () => {
  const ui = app(`<button onclick={() => { open = !open; x.target = 100; }}>Open</button><output>{x.current.toFixed(0)}</output><i>*</i>{#if open}<p in:zoom={{ from: 0.2 }}>Some text in a wide box</p>{/if}`,
    `import { Spring } from "svelte/motion"; import type { TransitionConfig } from "svelte/transition"; let open = $state(false); const x = new Spring(0);
const zoom = (_: Element, { from }: { from: number }, { direction }: { direction: "in" | "out" | "both" }): TransitionConfig => ({ duration: direction === "in" ? 600 : 0, css: (t) => \`transform: translateX(\${(1 - t) * 500}px) scale(\${from + (1 - from) * t})\` });`,
    `p { width: 500px; background: #ddd; color: black; } @keyframes turn { to { rotate: 1turn; } } i { display: inline-block; animation: turn 1s linear infinite; }`);
  assert.deepEqual(await problems(ui), []);
  await run(ui, async (s) => {
    const left = () => s.evaluate(`document.querySelector("p").getBoundingClientRect().left`);
    await s.act("click button");
    assert.ok(await left() > 400);
    assert.deepEqual(await s.page("lint()"), [], "it's outside of the window only for a moment");
    await s.actAndRest("click button; click button");
    assert.deepEqual([await left() < 10, await text(s, "output")], [true, "100"]);
    await s.actAndRest("click button; click button; wait 100");
    assert.ok(await left() > 100, "a wait at the end says which moment is wanted");
  });
});

test("a canvas is as large as in any page, however many pixels it has", async () => {
  const cases = { nothing: "", wide: "width: 100%", high: "height: 100px", most: "max-width: 200px", least: "min-width: 420px", square: "aspect-ratio: 1; width: 120px", ratio: "aspect-ratio: 4 / 1", placed: "position: absolute; inset: 0",
    full: "width: 100%; height: 100%", padded: "padding: 10px; border: 2px solid", shares: "flex: 1; min-width: 0", percent: "width: 50%; max-height: 60px" };
  const boxes = ["block", "flex", "column", "grid"], names = Object.keys(cases);
  const ui = app(`<main style:--room="{room}px">${boxes.map((box) => names.map((name) => `<div class="${box}"><canvas class="${name}" {@attach paint(() => {}, () => true)}></canvas></div><div class="${box}"><canvas class="plain ${name}"></canvas></div>`).join("\n")).join("\n")}</main><svelte:window onkeydown={(e) => { room = Number(e.key) * 100 + 1; }} />`,
    `import { paint } from "ui"; let room = $state(501);`, `div { width: var(--room); height: 203px; position: relative; overflow: hidden; } .flex, .column { display: flex; } .column { flex-direction: column; } .grid { display: grid; }
:global(:where(.plain)) { contain: none; contain-intrinsic-size: none; aspect-ratio: auto; }
${names.map((name) => `.${name} { ${cases[name]} }`).join("\n")}`);
  await run(ui, async (s) => {
    const compare = async (room) => {
      const sizes = await s.evaluate(`[...document.querySelectorAll("canvas")].map((c) => { const { width, height } = c.getBoundingClientRect(); return width.toFixed(1) + " x " + height.toFixed(1); })`);
      const other = boxes.flatMap((box, i) => names.map((name, k) => [`${name} in ${box} with ${room} px`, sizes[(i * names.length + k) * 2], sizes[(i * names.length + k) * 2 + 1]])).filter(([, painted, plain]) => painted !== plain);
      // WebKit stretches ordinary ones here and forgets their shape. Others keep it, so nobody misses that.
      const expected = process.platform === "win32" ? [] : ["most in flex", "least in flex"];
      assert.deepEqual(other.filter(([name]) => !expected.some((e) => name.startsWith(e))), []);
      assert.equal(sizes[0], "300.0 x 150.0");
    };
    await s.advance(200);
    await compare(501);
    for (const room of [0, 5, 3]) { await s.act(`key ${room}; wait 100`); await compare(room * 100 + 1); }
  }, { scale: 2 });
});

test("the user's settings can be others for a picture", async () => {
  const ui = app(`<p>{colorScheme.current} {reducedMotion.current}</p>`, `import { colorScheme, reducedMotion } from "ui";`,
    `:root { color-scheme: light dark; } p { color: light-dark(red, blue); width: 1px; height: 1px; @media (prefers-color-scheme: dark) { width: 2px; } } @media (prefers-reduced-motion) and (min-width: 10px) { p { height: 2px; } }`);
  const seen = (look) => run(ui, async (s) => [await text(s, "p"), ...(await s.evaluate(`(({ color, width, height }) => [color, width, height])(getComputedStyle(document.querySelector("p")))`))], { look });
  assert.deepEqual(await seen({ "prefers-color-scheme": "dark", "prefers-reduced-motion": "reduce" }), ["dark true", "rgb(0, 0, 255)", "2px", "2px"]);
  assert.deepEqual(await seen({ "prefers-color-scheme": "light", "prefers-reduced-motion": "no-preference" }), ["light false", "rgb(255, 0, 0)", "1px", "1px"]);
});

test("data stays as the app sent it when a UI replaces it", async () => {
  await run(app(`<output>{app.name} {app.mode} {app.items.length}</output>`, `import { app } from "host";`), async (s) => {
    await s.act('set name Other; set items[0].title Omega; set items []');
    assert.equal(await text(s, "output"), "Other dark 0");
    await assert.rejects(s.act("set nothing 1"), /no data called 'nothing'/);
  }, { data: structuredClone(DATA) });
});

// On Windows that's Chromium, on macOS and Linux WebKit. So a UI can't use anything that only one of them has.
test("targets of actions", async () => {
  const ui = app(`<ul class="programs"><li onclick={() => did.push("chrome")}>chrome.exe</li><li class="b" onclick={() => did.push("b")}>Stop all</li></ul>
<ul class="others"><li class="b" onclick={() => did.push("other b")}>c</li></ul>
<div class="card" ondragstart={(e) => { e.preventDefault(); }} onpointerdown={() => did.push("down")}>Fix it</div><div class="lane" onpointerup={() => did.push("up")}>Done</div><output>{did.join()}</output>`, `let did = $state<string[]>([]);`, "div { width: 80px; height: 30px; }");
  await run(ui, async (s) => {
    await s.act(`click "chrome.exe"; click .others .b; click "Stop all"; click ".programs .b"; drag "Fix it" "Done"`);
    assert.equal(await text(s, "output"), "chrome,other b,b,b,down,up");
    await assert.rejects(s.act("click Done"), /nothing matches Done\s+for a text, use quotes: "Done"/);
    await assert.rejects(s.act('click "Dome"'), /nothing matches "Dome"\s+texts on the page/);
    await assert.rejects(s.act('click ".lame"'), /nothing matches "\.lame"\s+classes on the page: .*\.lane/);
  });
});
test("this system's web view knows all the CSS that the kit allows", async () => {
  const all = (await kitValues()).map(([name, value]) => `${name}: ${value}`);
  assert.ok(all.length > 8000);
  const translated = all.map((css) => forBrowsers(css));
  const unknown = await run(app("<p>x</p>"), (s) => s.evaluate(`(() => { const { style } = document.createElement("p"); return ${JSON.stringify(translated)}.filter((css) => { style.cssText = css; return !style.length; }); })()`));
  // What the check warns about, and what nobody would write: the list is made by a program.
  assert.deepEqual(unknown.filter((line) => !(/\bsibling-/.test(line) && process.platform === "darwin") && !/^clip-path: path\(\w+, "a"\)$|^animation: auto (linear|none running)/.test(line)), []);
});
test("what a browser only knows by another name", async () => {
  const ui = app(`<p class="a">x</p><p style="user-select: none">y</p><p style:user-select={"none"}>z</p>`, "", ".a { user-select: none; app-region: drag; -webkit-backdrop-filter: blur(3px); }");
  await run(ui, async (s) => {
    const look = `(() => { const [a, b, c] = document.querySelectorAll("p"), css = (e) => getComputedStyle(e).webkitUserSelect; return [css(a), css(b), css(c), getComputedStyle(a).getPropertyValue("--app-region").trim(), getComputedStyle(a).backdropFilter]; })()`;
    assert.deepEqual(await s.evaluate(look), ["none", "none", "none", "drag", "blur(3px)"]);
  });
});
test("styles that are only wrong while the UI runs", async () => {
  const ui = app(`<main><p style:width={n} style:height="{n}px">a</p><p style="translate: {part / all}px 0; color: {color}">b</p><p style:--part={part / all}>c</p><p style={css}>d</p><p style:display={show}>e</p><p style:left={n > 1 ? "1px" : gone}>f</p>
<button onclick={() => { all = 2; css = "color: blue"; show = "table"; }}>x</button></main>`, `let n = $state(20), part = $state(0), all = $state(0), color = $state("red"), css = $state("colour: red; left: 3px"), show = $state("block"), gone = $state<string>();`);
  const said = async (s) => (await s.page("styles()")).map((style) => [style.what, checkValue(style)]).filter(([, problem]) => problem).map(([what, { message, fix }]) => `${what} ${message}${fix ? ` / ${fix}` : ""}`);
  await run(ui, async (s) => {
    assert.deepEqual(await said(s), [`<p> "a" width: '20' is not a valid value / add a unit: 20px`, `<p> "b" translate: 'NaNpx 0' comes from a value that is NaN`, `<p> "c" --part: 'NaN' comes from a value that is NaN`, `<p> "d" 'colour' is not supported / did you mean 'color'?`]);
    await s.act("click button");
    assert.deepEqual(await said(s), [`<p> "a" width: '20' is not a valid value / add a unit: 20px`, `<p> "e" display: table is not supported / use flex or grid`]);
    assert.deepEqual((await s.page('explain("p")')).given.map(({ name, understood }) => [name, understood]), [["width", false], ["height", true]]);
  });
});
test("lines under text, in all the ways to write them", async () => {
  const wavy = ["underline", "wavy", "rgb(255, 0, 0)"], css = (e) => `(({ textDecorationLine, textDecorationStyle, textDecorationColor, textDecorationThickness }) => [textDecorationLine, textDecorationStyle, textDecorationColor, textDecorationThickness])(getComputedStyle(document.querySelector("${e}")))`;
  const cases = [
    [`<p class="a">x</p>`, wavy], [`<p class="b">x</p>`, wavy], [`<p class="c">x</p>`, ["underline", "solid", "rgb(255, 0, 0)"]], [`<p class="d">x</p>`, ["underline", "solid", "rgb(255, 0, 0)", "3px"]], [`<p class="e">x</p>`, ["underline", "wavy", "rgb(255, 0, 0)", "4px"]],
    [`<p style="text-decoration: underline wavy red">x</p>`, wavy], [`<p style="text-decoration: underline {kind} red">x</p>`, wavy], [`<p style="color: blue; text-decoration: {on ? "underline wavy" : "none"} red">x</p>`, wavy],
    ["<p style={`text-decoration: underline ${kind} ${color}; color: blue`}>x</p>", wavy], [`<p style={on ? "text-decoration: underline wavy red" : ""}>x</p>`, wavy], [`<p style="{on ? 'text-decoration: underline wavy red' : ''}; color: blue">x</p>`, wavy],
    [`<p style="text-decoration: underline {width}px wavy {color}">x</p>`, [...wavy, "2px"]], [`<p style="text-decoration: underline var(--c)">x</p>`, ["underline", "solid", "rgb(255, 0, 0)"]],
    [`<p style:text-decoration="underline wavy red">x</p>`, wavy], [`<p style:text-decoration={on ? "underline wavy red" : "none"}>x</p>`, wavy], [`<p style:text-decoration="{line} {kind} {color}">x</p>`, wavy],
  ];
  const ui = app(`<main>${cases.map(([p]) => p).join("\n")}<button onclick={() => { on = false; line = "none"; }}>b</button></main>`, `let on = $state(true), kind = $state("wavy"), color = $state("red"), width = $state(2), line = $state("underline");`,
    `main { --c: red; --w: 4px; } .a { text-decoration: underline wavy red; } .b { text-decoration: wavy underline var(--c); } .c { text-decoration: underline var(--c); } .d { text-decoration: underline 3px var(--c); } .e { text-decoration: red wavy underline var(--w); }`);
  await run(ui, async (s) => {
    for (const [i, [p, expected]] of cases.entries()) assert.deepEqual((await s.evaluate(css(`p:nth-child(${i + 1})`))).slice(0, expected.length), expected, p);
    await s.act("click button");
    for (const i of [7, 9, 10, 14, 15]) assert.equal((await s.evaluate(css(`p:nth-child(${i + 1})`)))[0], "none", cases[i][0]);
  });
});
test("what an expression in a style becomes", async () => {
  const ui = app(`<p style="user-select: {on ? 'none' : 'text'}">x</p><p style={\`user-select: \${on ? "none" : "text"}; color: red\`}>x</p><p style="{on ? 'user-select: none' : 'user-select: text'}">x</p><p style={[on ? "user-select: none" : "user-select: text", "color: red"].filter(Boolean).join(";")}>x</p><p style:user-select={on ? "none" : "text"}>x</p><button onclick={() => (on = false)}>b</button>`, "let on = $state(true);");
  await run(ui, async (s) => {
    const look = `[...document.querySelectorAll("p")].map((p) => getComputedStyle(p).webkitUserSelect)`;
    assert.deepEqual(await s.evaluate(look), Array(5).fill("none"));
    await s.act("click button");
    assert.deepEqual((await s.evaluate(look)).map((v) => v === "none"), Array(5).fill(false));
  });
});
test("a UI knows whether it runs on macOS", async () => {
  await run(app("<output>{isMac}</output>", 'import { isMac } from "ui";'), async (s) => assert.equal(await text(s, "output"), String(process.platform === "darwin")));
});
