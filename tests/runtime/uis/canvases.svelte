<!-- Canvases in unusual situations, for scenarios/canvases.mjs. The engine must draw what a web view draws. -->
<script lang="ts">
  import { paint } from "ui";
  let bar: HTMLElement, list: HTMLElement;
  let measuring = $state(false), wide = $state(false), painted = $state(0), sizes = $state<(string | number)[][]>([]);
  let rests = 0;
  // Letters with many points: an outline is asked for when a text is measured, and when it's rotated.
  const letters = "@&%§8Ωß€ﷺ漢字鬱龘", fonts = ["40px system-ui", "italic 40px Georgia", "40px Consolas, Menlo, monospace", "bold 300px system-ui"];
</script>

<!-- Measures and scrolls other elements in the middle of drawing. -->
<canvas class="busy" {@attach paint((g, t, w, h) => {
  g.fillStyle = "#c03030";
  g.fillRect(0, 0, w / 2, h);
  g.fillStyle = "white";
  g.font = "bold 30px system-ui";
  g.fillText("before", 20, 60);
  const { width } = bar.getBoundingClientRect();
  list.scrollTo(0, 120);
  g.fillStyle = "#30a050";
  g.fillRect(w / 2, 0, width, h);
  g.fillStyle = "white";
  g.fillText("after", w / 2 + 20, 60);
  list.scrollTop;
  g.fillStyle = "#3050c0";
  g.fillRect(0, h - 30, w, 30);
})}></canvas>
<div class="bar" bind:this={bar}></div>
<div class="list" bind:this={list}>{#each { length: 12 } as _, i}<div style:background="oklch(0.6 0.15 {i * 30})">{i}</div>{/each}</div>

<!-- Draws nothing by itself, but follows its size. -->
<button onclick={() => (wide = !wide)}>size</button>
<div class="frame" style:width={wide ? "500px" : "200px"}><canvas {@attach paint((g, t, w, h) => {
  rests++;
  g.lineWidth = 10;
  g.strokeStyle = "#e0b020";
  g.strokeRect(5, 5, w - 10, h - 10);
}, () => false)}></canvas></div>
<button onclick={() => (painted = rests)}>count</button>

<canvas class="letters" {@attach paint((g, t, w, h) => {
  g.fillStyle = "#e0e0ff";
  g.translate(20, 30);
  g.rotate(0.1);
  g.font = "40px system-ui";
  g.fillText("@&%§8Ωß€", 0, 20);
}, () => false)}></canvas>
<button onclick={() => (measuring = true)}>measure</button>
{#if measuring}
  <canvas class="hidden" {@attach paint((g) => {
    const found: (string | number)[][] = [];
    for (const font of fonts) {
      g.font = font;
      for (const letter of letters) {
        const m = g.measureText(letter);
        found.push([letter, m.width, m.actualBoundingBoxAscent, m.actualBoundingBoxDescent]);
      }
    }
    queueMicrotask(() => (sizes = found));
  }, () => false)}></canvas>
{/if}

<style>
  :global(body) { background: #101018; color: white; }
  canvas { display: block; }
  .busy { width: 600px; height: 160px; }
  .bar { width: 300px; height: 20px; background: #806020; }
  .list { width: 300px; height: 80px; overflow: auto; }
  .list div { height: 40px; }
  .frame { height: 100px; }
  .frame canvas { width: 100%; height: 100%; }
  .letters { width: 600px; height: 120px; }
  .hidden { width: 10px; height: 10px; }
  button { display: block; width: 100px; height: 30px; }
</style>
