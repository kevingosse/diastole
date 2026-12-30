<script lang="ts">
  import { app } from "host";
  import { Spring } from "svelte/motion";

  /** Every song on one colour wheel. The current one always turns to the top. */
  let { okHue }: { okHue: (hsl: number) => number } = $props();

  let over = $state("");
  const songs = $derived([...app.tracks].sort((a, b) => okHue(a.hue) - okHue(b.hue)));
  const step = $derived(360 / Math.max(1, songs.length));
  const at = $derived(songs.findIndex((t) => t.id === app.currentId));
  const label = $derived(app.tracks.find((t) => t.id === over)?.title ?? "Pick by colour");

  const turn = new Spring(0, { stiffness: 0.05, damping: 0.38 });
  $effect(() => {
    const now = turn.target;
    const d = ((((-at * step - now) % 360) + 540) % 360) - 180;
    if (Math.abs(d) > 0.01) turn.target = now + d;
  });

  function wedge(r0: number, r1: number, deg: number): string {
    const a = ((deg / 2) * Math.PI) / 180;
    const p = (r: number, s: number) => `${(r * Math.sin(a) * s).toFixed(2)} ${(-r * Math.cos(a)).toFixed(2)}`;
    return `M${p(r0, -1)}L${p(r1, -1)}A${r1} ${r1} 0 0 1 ${p(r1, 1)}L${p(r0, 1)}A${r0} ${r0} 0 0 0 ${p(r0, -1)}Z`;
  }
</script>

<div class="wheel">
  <svg viewBox="-80 -80 160 160">
    <g transform={`rotate(${turn.current})`}>
      {#each songs as t, i (t.id)}
        <g transform={`rotate(${i * step})`}>
          <path
            class={["song", { on: i === at }]}
            role="button"
            tabindex="-1"
            aria-label={`Play ${t.title}`}
            d={wedge(44, 66, step - 1.6)}
            style:--c={okHue(t.hue)}
            onpointerenter={() => (over = t.id)}
            onpointerleave={() => (over = "")}
            onclick={() => app.play(t.id)}
          />
        </g>
      {/each}
    </g>
  </svg>
  <span>{label}</span>
</div>

<style>
  .wheel { position: relative; width: 100%; aspect-ratio: 1; }
  svg { display: block; width: 100%; height: 100%; overflow: visible; }
  .song {
    fill: oklch(calc(0.64 + 0.17 * max(0, cos((var(--c) - 100) * 1deg))) 0.19 var(--c));
    cursor: pointer;
    transform-origin: 0 0;
    transition: transform 320ms cubic-bezier(0.3, 1.7, 0.4, 1), fill 200ms;
  }
  .song:hover { transform: scale(1.12); }
  .song.on { fill: var(--ink); transform: scale(1.18); }
  span {
    position: absolute;
    inset: 0;
    display: grid;
    place-items: center;
    place-content: center;
    padding: 0 30%;
    font: 600 12px/14px system-ui;
    text-align: center;
    pointer-events: none;
  }
</style>
