<!-- packages/probe, written for the kit: a UI under remote control. The test writes an order into the app's data, the probe
     does it and reports back. -->
<script lang="ts">
  import { untrack } from "svelte";
  import { app } from "host";
  import { paint } from "ui";

  type Order = { to: string; do: string; a: number; b: number };
  const name = "{{name}}";
  let generation = $state(0);
  let blank = $state.raw<() => boolean>(() => false), broken = $state.raw<() => boolean>(() => false);  // functions aren't kept for the next UI
  let width = $state(0), height = $state(0), ratio = $state(0);
  let input: HTMLInputElement;
  let focused = "", frames = 0, began = performance.now(), sets = 0;
  generation += 1;

  const report = (what: string, value: unknown) => app.report(JSON.stringify({ from: name, what, value }));
  const explode = () => { throw new Error("I was told to"); };

  const orders: Record<string, (order: Order) => void> = {
    loop() { for (;;); },
    blank() { blank = () => true; },
    fatal() { broken = () => true; },
    flood() { setInterval(() => { for (let i = 0; i < 2000; i++) app.report("x"); }, 1); },
    "flood in an endless loop"() { for (;;) app.report("x"); },
    "flood with long texts"() { const text = "x".repeat(20 << 20); for (;;) app.report(text); },
    "flood while asleep"(order) { setTimeout(() => orders["flood in an endless loop"](order), 500); },
    frames() { report("frames", { count: frames, ms: performance.now() - began }); frames = 0; began = performance.now(); },
    size() { report("size", [width, height, ratio]); },
    "focus the input"() { input.focus(); },
    focus() { report("focus", { element: focused }); },
    data() { report("data", { sets, data: { order: app.order, counter: app.counter, items: app.items }, wave: [...app.wave] }); },
    async add({ a, b }) {
      try { report("sum", await app.add(a, b)); } catch (error) { report("no sum", (error as Error).message); }
    },
  };

  let done = app.order;  // whatever is there at the start was meant for an earlier UI
  $effect(() => {
    if (app.order === done) return;
    const order: Order = JSON.parse(done = app.order);
    if (order.to === name) untrack(() => orders[order.do](order));
  });
  $effect(() => {
    void [app.counter, app.items.length, app.items.some((item) => item.on)];
    untrack(() => sets++);
  });
  $effect(() => untrack(() => report("mounted", { generation })));
</script>

<svelte:window bind:innerWidth={width} bind:innerHeight={height} bind:devicePixelRatio={ratio} />

{#if !blank()}
  <main>
    <h1 title="This is {name}{app.counter || ''}">{broken() ? explode() : name}</h1>
    <input id="input" value="hello" bind:this={input} onfocus={() => (focused = "input")} onblur={() => (focused = "")}>
    <!-- Something always moves, so there is a new picture for every frame. -->
    <canvas {@attach paint((g) => {
      g.fillStyle = "white";
      g.fillRect(++frames % 200, 0, 60, 60);
    })}></canvas>
    <i></i>
  </main>
{/if}

<style>
  main { position: relative; height: 100%; background: {{color}}; color: white; font: 40px "Segoe UI"; overflow: hidden; }
  h1 { margin: 27px 0; }
  input { width: 150px; font-size: 14px; }
  canvas { position: absolute; left: 0; bottom: 0; width: 260px; height: 60px; }
  i { position: absolute; right: 0; bottom: 0; width: 6px; height: 6px; background: white; }
</style>
