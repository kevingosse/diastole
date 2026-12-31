<script lang="ts">
  import { app } from "host";
  import type { Track } from "host";

  /** The running order as a printed bar: width is duration, colour is the track. */
  let { tracks, okHue }: { tracks: Track[]; okHue: (hsl: number) => number } = $props();
</script>

<div class="strip">
  {#each tracks as t, i (t.id)}
    <button
      class={["band", { on: t.id === app.currentId }]}
      style:--c={okHue(t.hue)}
      style:--d={t.durationSec}
      style:--i={i}
      style:--p={t.id === app.currentId ? app.positionSec / t.durationSec : 0}
      aria-label={`Play ${t.title}`}
      onclick={() => app.play(t.id)}
    >
      <span>{t.title}</span>
    </button>
  {/each}
</div>

<style>
  .strip { display: flex; flex: none; gap: 2px; height: 58px; }
  .band {
    position: relative;
    flex: var(--d) 1 0;
    min-width: 0;
    padding: 0;
    border: 0;
    overflow: hidden;
    cursor: pointer;
    background: oklch(calc(0.64 + 0.17 * max(0, cos((var(--c) - 100) * 1deg))) 0.19 var(--c));
    transition: flex-grow 420ms cubic-bezier(0.25, 1.3, 0.4, 1);
    animation: grow 620ms cubic-bezier(0.2, 0.9, 0.2, 1) calc(var(--i) * 22ms) backwards;
  }
  .on { box-shadow: inset 0 0 0 3px var(--ink); }
  .band:hover, .band:focus-visible { flex-grow: calc(var(--d) + 700); outline: none; }
  .band::before {
    content: "";
    position: absolute;
    top: 0;
    left: 0;
    height: 14px;
    width: calc(var(--p) * 100%);
    background: var(--ink);
  }
  span {
    position: absolute;
    left: 10px;
    bottom: 8px;
    white-space: nowrap;
    font: 650 13px/1 system-ui;
    color: oklch(0.2 0.045 var(--c));
    opacity: 0;
    translate: 0 8px;
    transition: opacity 160ms, translate 260ms cubic-bezier(0.2, 0.9, 0.2, 1);
  }
  .band:hover span, .band:focus-visible span { opacity: 1; translate: 0 0; }
  @keyframes grow { from { clip-path: inset(100% 0 0 0); } to { clip-path: inset(0 0 0 0); } }
</style>
