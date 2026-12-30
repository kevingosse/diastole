<script lang="ts">
  import { app } from "host";
  import type { Track } from "host";
  import { paint } from "ui";
  import { flip } from "svelte/animate";
  import { cubicOut } from "svelte/easing";
  import { fly } from "svelte/transition";
  import Cover from "./Cover.svelte";

  type Key = "none" | "title" | "album" | "plays" | "durationSec";
  let { tracks, seedOf, sortable = false, plain = false }: { tracks: Track[]; seedOf: (album: string) => number; sortable?: boolean; plain?: boolean } = $props();

  let sort = $state<Key>("none");
  let down = $state(false);
  const rows = $derived.by(() => {
    if (sort === "none") return tracks;
    const dir = down ? -1 : 1;
    const out = [...tracks];
    if (sort === "title") out.sort((a, b) => a.title.localeCompare(b.title) * dir);
    else if (sort === "album") out.sort((a, b) => a.album.localeCompare(b.album) * dir);
    else if (sort === "plays") out.sort((a, b) => (a.plays - b.plays) * dir);
    else out.sort((a, b) => (a.durationSec - b.durationSec) * dir);
    return out;
  });
  function by(key: Key) {
    if (sort === key) down = !down;
    else {
      sort = key;
      down = key === "plays";
    }
  }

  const fmt = (s: number) => `${Math.floor(s / 60)}:${String(Math.floor(s % 60)).padStart(2, "0")}`;

  let live = false;
  $effect(() => {
    live = app.playing;
  });
  const meter = [0, 0, 0, 0];
  function eq(g: CanvasRenderingContext2D, _t: number, w: number, h: number) {
    g.clearRect(0, 0, w, h);
    g.fillStyle = "#fff";
    for (let i = 0; i < 4; i++) {
      const goal = live ? app.spectrum[2 + i * 9] : 0;
      meter[i] += (goal - meter[i]) * 0.3;
      const tall = 3 + (h - 3) * Math.min(1, meter[i]);
      g.fillRect(i * (w / 4), h - tall, w / 4 - 1.5, tall);
    }
  }
</script>

{#snippet head(key: Key, label: string, cls: string)}
  <button class={["th", cls, { on: sort === key, down }]} onclick={() => by(key)}>{label}<i></i></button>
{/snippet}

<div class={["list", { plain }]}>
  {#if sortable}
    <div class="row headrow">
      <span></span>
      {@render head("title", "Title", "")}
      {@render head("album", "Album", "album")}
      {@render head("plays", "Plays", "plays")}
      <span></span>
      <span></span>
      {@render head("durationSec", "Time", "time")}
    </div>
  {/if}
  {#each rows as t (t.id)}
    <div class={["row", "sleeve", { on: t.id === app.currentId }]} animate:flip={{ duration: 420, easing: cubicOut }} in:fly|global={{ y: 16, duration: 420, delay: Math.min(tracks.indexOf(t), 14) * 24, easing: cubicOut }}>
      <button class="hit" aria-label={`Play ${t.title}`} onclick={() => (t.id === app.currentId && app.playing ? app.pause() : app.play(t.id))}></button>
      <span class="art">
        <Cover hue={t.hue} genre={t.genre} seed={seedOf(t.album)} />
        <span class="veil">
          {#if t.id === app.currentId}
            <canvas class="eq" {@attach paint(eq)}></canvas>
          {:else}
            <svg viewBox="0 0 10 10"><path d="M2 1L9 5L2 9Z" /></svg>
          {/if}
        </span>
      </span>
      <span class="name"><b>{t.title}</b><small>{t.artist}</small></span>
      <span class="album">{t.album}</span>
      <span class="plays">{t.plays}</span>
      <button class={["mini", "like", { liked: t.liked }]} aria-label={t.liked ? "Unlike" : "Like"} aria-pressed={t.liked} onclick={() => app.toggleLike(t.id)}>
        <svg viewBox="0 0 16 16"><path d="M8 14C3 10.4 1.4 8 1.4 5.4A3.3 3.3 0 0 1 8 4.2A3.3 3.3 0 0 1 14.6 5.4C14.6 8 13 10.4 8 14Z" /></svg>
      </button>
      <button class="mini add" aria-label={`Add ${t.title} to queue`} onclick={() => app.enqueue(t.id)}>
        <svg viewBox="0 0 16 16"><path d="M8 2V14M2 8H14" /></svg>
      </button>
      <span class="time">{fmt(t.durationSec)}</span>
    </div>
  {/each}
</div>

<style>
  .list { display: flex; flex-direction: column; container-type: inline-size; }
  .row {
    position: relative;
    display: grid;
    grid-template-columns: 40px minmax(0, 1.5fr) minmax(0, 1fr) 44px 26px 26px 42px;
    align-items: center;
    column-gap: 10px;
    height: 54px;
    padding: 0 12px 0 7px;
    border-bottom: 1px solid color-mix(in oklch, var(--ink) 18%, transparent);
    transition: background-color 160ms, color 160ms;
  }
  .row:not(.headrow, .on):hover { background: color-mix(in oklch, var(--ink) 10%, transparent); }
  .row.on { background: var(--ink); color: var(--paper); border-color: transparent; }
  .hit { position: absolute; inset: 0; border: 0; padding: 0; background: none; cursor: pointer; }
  .hit:focus-visible { outline: 2px solid var(--ink); outline-offset: -2px; }

  .art { position: relative; width: 40px; height: 40px; overflow: hidden; pointer-events: none; }
  .veil { position: absolute; inset: 0; display: grid; place-items: center; background: oklch(0.2 0.045 var(--h) / 0.62); opacity: 0; transition: opacity 160ms; }
  .veil svg { width: 14px; height: 14px; fill: #fff; scale: 0.4; transition: scale 300ms cubic-bezier(0.3, 1.7, 0.4, 1); }
  .row:hover .veil, .on .veil { opacity: 1; }
  .row:hover .veil svg { scale: 1; }
  .eq { width: 20px; height: 18px; }

  .name { display: flex; flex-direction: column; min-width: 0; gap: 2px; pointer-events: none; transition: translate 260ms cubic-bezier(0.2, 0.9, 0.2, 1); }
  .row:hover .name { translate: 4px 0; }
  b { font-size: 15px; font-weight: 650; letter-spacing: -0.01em; white-space: nowrap; overflow: hidden; text-overflow: ellipsis; }
  small { font-size: 12.5px; opacity: 0.72; white-space: nowrap; overflow: hidden; text-overflow: ellipsis; }
  .album { font-size: 13px; opacity: 0.8; white-space: nowrap; overflow: hidden; text-overflow: ellipsis; pointer-events: none; }
  .plays, .time { font-size: 13px; text-align: right; font-variant-numeric: tabular-nums; pointer-events: none; }
  .plays { opacity: 0.6; }

  .mini { position: relative; width: 26px; height: 26px; padding: 5px; border: 0; background: none; color: inherit; cursor: pointer; transition: scale 200ms; }
  .mini:active { scale: 0.8; }
  .mini svg { display: block; width: 16px; height: 16px; fill: none; stroke: currentColor; stroke-width: 1.6; }
  .like { opacity: 0; transition: opacity 160ms, scale 200ms; }
  .add { opacity: 0; transition: opacity 160ms, scale 200ms, rotate 300ms cubic-bezier(0.3, 1.6, 0.4, 1); }
  .add:hover { rotate: 90deg; }
  .row:hover .like, .row:hover .add, .like.liked, .mini:focus-visible { opacity: 1; }
  .like.liked svg { fill: currentColor; animation: pop 420ms cubic-bezier(0.3, 1.8, 0.4, 1); }
  @keyframes pop { from { scale: 0.3; } }

  .headrow { height: 34px; }
  .th { display: flex; align-items: center; gap: 5px; padding: 0; border: 0; background: none; color: inherit; font: 600 12.5px/1 system-ui; opacity: 0.65; cursor: pointer; }
  .headrow .th { pointer-events: auto; }
  .th:hover, .th.on { opacity: 1; }
  .th.plays, .th.time { justify-content: flex-end; }
  .th i { width: 0; height: 7px; background: currentColor; clip-path: polygon(0 100%, 50% 0, 100% 100%); transition: width 200ms, rotate 260ms; }
  .th.on i { width: 7px; }
  .th.on.down i { rotate: 180deg; }

  .plain .row { grid-template-columns: 40px minmax(0, 1fr) 44px 26px 26px 42px; }
  .plain .album { display: none; }

  @container (max-width: 520px) {
    .row, .plain .row { grid-template-columns: 40px minmax(0, 1fr) 26px 26px 42px; }
    .album, .plays { display: none; }
  }
</style>
