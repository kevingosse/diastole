<script lang="ts">
  import { app } from "host";
  import type { Track } from "host";
  import { fly } from "svelte/transition";
  import { flip } from "svelte/animate";
  import { cubicOut } from "svelte/easing";
  import Visual from "./Visual.svelte";
  import Cover from "./Cover.svelte";

  let { hue, seedOf, stage = $bindable(false), mode = $bindable(0) }: { hue: number; seedOf: (album: string) => number; stage?: boolean; mode?: number } = $props();

  const cur = $derived(app.tracks.find((t) => t.id === app.currentId));
  const dur = $derived(cur?.durationSec ?? 1);
  const fmt = (s: number) => `${Math.floor(s / 60)}:${String(Math.floor(s % 60)).padStart(2, "0")}`;
  const clamp = (x: number) => Math.min(1, Math.max(0, x));

  // The queue only animates its move once the poster has been unfolded.
  let moved = $state(false);
  $effect(() => {
    if (stage) moved = true;
  });

  // The title is set as large as the poster allows, on one line or two.
  let titleW = $state(320);
  let titleH = $state(90);
  /** Rough width in em of the bold system font: text cannot be measured outside paint(). */
  function em(s: string): number {
    let sum = 0;
    for (const ch of s) {
      if ("iljI.,'!:;".includes(ch)) sum += 0.31;
      else if ("ftr-/ ".includes(ch)) sum += 0.4;
      else if ("mMwW".includes(ch)) sum += 0.93;
      else if ("cszJ".includes(ch)) sum += 0.5;
      else if ("ADGHNOQUVCKXRBP&".includes(ch)) sum += 0.74;
      else sum += 0.61;
    }
    return sum - s.length * 0.035;
  }
  const fit = $derived.by(() => {
    const words = (cur?.title ?? "Nothing playing").split(" ");
    const whole = words.join(" ");
    let best = { lines: [whole], size: Math.min(titleW / em(whole), titleH * 0.82) };
    for (let i = 1; i < words.length; i++) {
      const a = words.slice(0, i).join(" ");
      const b = words.slice(i).join(" ");
      // Equal sizes go to the more even break.
      const size = Math.min(titleW / Math.max(em(a), em(b)), titleH * 0.45) - Math.abs(em(a) - em(b)) * 0.05;
      if (size > best.size) best = { lines: [a, b], size };
    }
    return best;
  });

  // Seek
  let seekW = $state(1);
  let seekX = $state(0);
  let seeking = $state(false);
  // Volume
  let volW = $state(1);
  let voling = $state(false);
  let before = $state(0.7);
  function mute() {
    if (app.volume > 0) {
      before = app.volume;
      app.setVolume(0);
    } else app.setVolume(before);
  }

  // Queue. The same track may be queued twice, so keys count repeats.
  type Entry = { key: string; track: Track };
  const queue = $derived.by(() => {
    const seen = new Map<string, number>();
    const out: Entry[] = [];
    for (const id of app.queue) {
      const track = app.tracks.find((t) => t.id === id);
      if (!track) continue;
      const n = (seen.get(id) ?? 0) + 1;
      seen.set(id, n);
      out.push({ key: `${id}/${n}`, track });
    }
    return out;
  });
  const left = $derived(queue.reduce((sum, q) => sum + q.track.durationSec, 0));

  // Drag to reorder: rows make room while dragging, the app is told once, on release.
  const ROW = 42;
  let from = $state(-1);
  let startY = $state(0);
  let dy = $state(0);
  const to = $derived(from < 0 ? -1 : Math.min(queue.length - 1, Math.max(0, from + Math.round(dy / ROW))));
  function shift(i: number): number {
    if (from < 0) return 0;
    if (i === from) return dy;
    if (from < i && i <= to) return -ROW;
    if (to <= i && i < from) return ROW;
    return 0;
  }
  function drop() {
    if (from >= 0 && to !== from) app.moveInQueue(from, to);
    from = -1;
    dy = 0;
  }
</script>

<section class={["poster", { stage, folded: moved && !stage }]}>
  <div class="viz">
    <Visual {hue} {mode} />
    <button class="unfold" aria-label={stage ? "Fold the poster" : "Unfold the poster"} onclick={() => (stage = !stage)}>
      <svg viewBox="0 0 20 20"><path class="a" d={stage ? "M17 8H12V3" : "M12 3H17V8"} /><path class="b" d={stage ? "M3 12H8V17" : "M8 17H3V12"} /></svg>
    </button>
    <div class="modes" role="group" aria-label="Visualiser">
      <button class={{ on: mode === 0 }} aria-label="Arcs" onclick={() => (mode = 0)}><svg viewBox="0 0 20 20"><path d="M4 16A12 12 0 0 1 16 4M9 16A7 7 0 0 1 16 9" /></svg></button>
      <button class={{ on: mode === 1 }} aria-label="Columns" onclick={() => (mode = 1)}><svg viewBox="0 0 20 20"><path d="M5 16V9M10 16V4M15 16V12" /></svg></button>
      <button class={{ on: mode === 2 }} aria-label="Dots" onclick={() => (mode = 2)}><svg viewBox="0 0 20 20"><circle cx="6" cy="14" r="2.6" /><circle cx="13.5" cy="14" r="1.8" /><circle cx="6" cy="6.5" r="1.8" /><circle cx="13.5" cy="6.5" r="1" /></svg></button>
    </div>
  </div>

  <div class="block">
    <div class="titles" bind:clientWidth={titleW} bind:clientHeight={titleH}>
      {#key cur?.id}
        <h2 style:font-size={`${fit.size}px`} out:fly={{ y: -26, duration: 220 }}>
          {#each fit.lines as line, i (i)}
            <span class="line"><span style:--i={i}>{line}</span></span>
          {/each}
        </h2>
      {/key}
    </div>
    <div class="by">
      <span class="who">{cur?.artist ?? "Pick a song from the wall"}</span>
      <span class="from">{cur ? `${cur.album}, ${cur.year}` : ""}</span>
      {#if cur}
        <button class={["heart", { liked: cur.liked }]} aria-label={cur.liked ? "Unlike" : "Like"} aria-pressed={cur.liked} onclick={() => app.toggleLike(cur.id)}>
          <svg viewBox="0 0 16 16"><path d="M8 14C3 10.4 1.4 8 1.4 5.4A3.3 3.3 0 0 1 8 4.2A3.3 3.3 0 0 1 14.6 5.4C14.6 8 13 10.4 8 14Z" /></svg>
        </button>
      {/if}
    </div>

    <div
      class={["seek", { held: seeking }]}
      role="slider"
      tabindex="0"
      aria-label="Seek"
      aria-valuemin={0}
      aria-valuemax={dur}
      aria-valuenow={Math.round(app.positionSec)}
      bind:clientWidth={seekW}
      style:--p={app.positionSec / dur}
      style:--x={`${seekX}px`}
      style:--bar={30 / dur}
      onpointerdown={(e) => {
        seeking = true;
        e.currentTarget.setPointerCapture(e.pointerId);
        app.seek(clamp(e.offsetX / seekW) * dur);
      }}
      onpointermove={(e) => {
        seekX = clamp(e.offsetX / seekW) * seekW;
        if (seeking) app.seek(clamp(e.offsetX / seekW) * dur);
      }}
      onpointerup={() => (seeking = false)}
      onpointercancel={() => (seeking = false)}
    >
      <span class="rail"></span>
      <span class="fill"></span>
      <span class="head"></span>
      <span class="tip">{fmt(clamp(seekX / seekW) * dur)}</span>
    </div>
    <div class="clock"><span>{fmt(app.positionSec)}</span><span>{fmt(dur)}</span></div>

    <div class="transport">
      <button class="play" aria-label={app.playing ? "Pause" : "Play"} onclick={() => (app.playing ? app.pause() : app.play())}>
        <span class={["half", "l", { bars: app.playing }]}></span><span class={["half", "r", { bars: app.playing }]}></span>
      </button>
      <button class="ctl prev" aria-label="Previous" onclick={() => app.previous()}><svg viewBox="0 0 20 20"><path d="M17 3V17L6 10ZM3 3H5.4V17H3Z" /></svg></button>
      <button class="ctl next" aria-label="Next" onclick={() => app.next()}><svg viewBox="0 0 20 20"><path d="M3 3V17L14 10ZM14.6 3H17V17H14.6Z" /></svg></button>
      <button class={["ctl", "opt", { on: app.shuffle }]} aria-label="Shuffle" aria-pressed={app.shuffle} onclick={() => app.setShuffle(!app.shuffle)}>
        <svg viewBox="0 0 20 20" class="line"><path d="M2 5H6L13 15H18M2 15H6L8 12.2M11 7.8L13 5H18M15.5 2.5L18 5L15.5 7.5M15.5 12.5L18 15L15.5 17.5" /></svg>
      </button>
      <!-- the repeat sign from sheet music -->
      <button class={["ctl", "opt", { on: app.repeat !== "off" }]} aria-label={`Repeat: ${app.repeat}`} onclick={() => app.cycleRepeat()}>
        <svg viewBox="0 0 20 20"><path d="M14 2H17.4V18H14ZM10.6 2H12V18H10.6Z" /><circle cx="6.6" cy="7" r="1.7" /><circle cx="6.6" cy="13" r="1.7" /></svg>
        {#if app.repeat === "one"}<em in:fly={{ y: 6, duration: 200 }}>1</em>{/if}
      </button>
      <!-- a crescendo hairpin: opens towards loud -->
      <div
        class={["vol", { held: voling }]}
        role="slider"
        tabindex="0"
        aria-label="Volume"
        aria-valuemin={0}
        aria-valuemax={100}
        aria-valuenow={Math.round(app.volume * 100)}
        bind:clientWidth={volW}
        style:--v={app.volume}
        ondblclick={mute}
        onwheel={(e) => app.setVolume(clamp(app.volume - Math.sign(e.deltaY) * 0.05))}
        onpointerdown={(e) => {
          voling = true;
          e.currentTarget.setPointerCapture(e.pointerId);
          app.setVolume(clamp(e.offsetX / volW));
        }}
        onpointermove={(e) => {
          if (voling) app.setVolume(clamp(e.offsetX / volW));
        }}
        onpointerup={() => (voling = false)}
        onpointercancel={() => (voling = false)}
      >
        <span class="pin"></span><span class="loud"></span>
      </div>
    </div>
  </div>

  <div class="queue">
    <header><h3>Next</h3>{#key queue.length}<span class="tally">{queue.length ? `${queue.length} ${queue.length === 1 ? "song" : "songs"}, ${Math.round(left / 60)} min` : "Nothing queued"}</span>{/key}</header>
    <ol class={{ dragging: from >= 0 }}>
      {#each queue as q, i (q.key)}
        <li
          class={["sleeve", { lift: i === from }]}
          style:--y={`${shift(i)}px`}
          animate:flip={{ duration: 300, easing: cubicOut }}
          in:fly={{ x: 40, duration: 320, easing: cubicOut }}
          out:fly={{ x: 60, duration: 200 }}
          onpointerdown={(e) => {
            e.currentTarget.setPointerCapture(e.pointerId);
            from = i;
            startY = e.clientY;
            dy = 0;
          }}
          onpointermove={(e) => {
            if (from >= 0) dy = e.clientY - startY;
          }}
          onpointerup={drop}
          onpointercancel={drop}
          ondblclick={() => app.play(q.track.id)}
        >
          <span class="thumb"><Cover hue={q.track.hue} genre={q.track.genre} seed={seedOf(q.track.album)} /></span>
          <span class="what"><b>{q.track.title}</b><small>{q.track.artist}</small></span>
          <span class="len">{fmt(q.track.durationSec)}</span>
          <button class="drop" aria-label={`Remove ${q.track.title}`} onpointerdown={(e) => e.stopPropagation()} onclick={() => app.removeFromQueue(i)}>
            <svg viewBox="0 0 16 16"><path d="M3 3L13 13M13 3L3 13" /></svg>
          </button>
        </li>
      {/each}
    </ol>
  </div>
</section>

<style>
  .poster {
    --blk: 268px;
    --que: 204px;
    --side: 0px;
    --pad: 26px;
    position: absolute;
    z-index: 5;
    top: 0;
    right: 0;
    bottom: 0;
    width: var(--posterw);
    overflow: hidden;
    background: var(--poster);
    color: var(--ink);
    transition: width 760ms cubic-bezier(0.7, 0, 0.15, 1);
  }
  .poster.stage { --blk: 336px; --que: 100%; --side: 316px; --pad: 44px; width: 100%; }

  .viz, .block, .queue { position: absolute; }
  .viz, .block { transition: width 760ms cubic-bezier(0.7, 0, 0.15, 1), height 760ms cubic-bezier(0.7, 0, 0.15, 1), bottom 760ms cubic-bezier(0.7, 0, 0.15, 1), padding 760ms cubic-bezier(0.7, 0, 0.15, 1); }
  .viz { top: 0; left: 0; width: calc(100% - var(--side)); height: calc(100% - var(--blk) - var(--que)); }
  .stage .viz { height: calc(100% - var(--blk)); }
  .block { left: 0; bottom: var(--que); width: calc(100% - var(--side)); height: var(--blk); padding: 0 var(--pad) 18px; display: flex; flex-direction: column; justify-content: flex-end; }
  .stage .block { bottom: 0; padding-bottom: 34px; }
  .queue { right: 0; bottom: 0; width: 100%; height: var(--que); padding: 0 calc(var(--pad) - 10px) 0 var(--pad); display: flex; flex-direction: column; background: var(--poster-low); }
  /* It leaves by the bottom edge, changes shape while out of sight, and comes back in from the side. */
  .queue { transition: width 0s 240ms, height 0s 240ms, padding 0s 240ms; }
  .stage .queue { width: var(--side); padding: 20px 16px 0 24px; animation: to-side 860ms linear; }
  .folded .queue { animation: to-foot 860ms linear; }
  @keyframes to-side {
    0% { translate: 0 0; animation-timing-function: cubic-bezier(0.6, 0, 1, 0.6); }
    27.9% { translate: 0 100%; }
    28% { translate: 100% 0; }
    45% { translate: 100% 0; animation-timing-function: cubic-bezier(0.16, 1, 0.3, 1); }
    100% { translate: 0 0; }
  }
  @keyframes to-foot {
    0% { translate: 0 0; animation-timing-function: cubic-bezier(0.6, 0, 1, 0.6); }
    27.9% { translate: 100% 0; }
    28% { translate: 0 100%; }
    60% { translate: 0 100%; animation-timing-function: cubic-bezier(0.16, 1, 0.3, 1); }
    100% { translate: 0 0; }
  }

  .unfold, .modes button { width: 34px; height: 34px; padding: 7px; border: 0; background: none; color: var(--ink); cursor: pointer; }
  .unfold { position: absolute; top: 12px; right: 12px; background: var(--ink); color: var(--paper); box-shadow: 0 0 0 3px var(--poster); transition: scale 240ms cubic-bezier(0.3, 1.6, 0.4, 1); }
  .unfold:hover { scale: 1.12; }
  .unfold:active { scale: 0.94; }
  .unfold svg, .modes svg { display: block; width: 20px; height: 20px; fill: none; stroke: currentColor; stroke-width: 2; }
  .unfold path { transition: transform 300ms cubic-bezier(0.3, 1.6, 0.4, 1); transform-origin: 10px 10px; }
  .unfold:hover .a { transform: translate(1.5px, -1.5px); }
  .unfold:hover .b { transform: translate(-1.5px, 1.5px); }
  .modes { position: absolute; top: 12px; right: 52px; display: flex; background: var(--poster); opacity: 0; translate: 12px 0; transition: opacity 200ms, translate 300ms cubic-bezier(0.2, 0.9, 0.2, 1); }
  .viz:hover .modes, .modes:focus-within, .stage .modes { opacity: 1; translate: 0 0; }
  .modes button { opacity: 0.55; transition: opacity 160ms, background-color 160ms, color 160ms; }
  .modes button:hover { opacity: 1; }
  .modes button.on { opacity: 1; background: color-mix(in oklch, var(--ink) 16%, transparent); }
  .modes circle { fill: currentColor; stroke: none; }

  .titles { position: relative; flex: 1; min-height: 0; }
  h2 {
    position: absolute;
    left: -2px;
    right: 0;
    bottom: 0.09em;
    margin: 0;
    font-family: system-ui;
    font-weight: 750;
    line-height: 0.98;
    letter-spacing: -0.035em;
    white-space: nowrap;
  }
  .line { display: block; overflow: hidden; padding: 0 0.1em 0.2em 0; margin: 0 -0.1em -0.2em 0; }
  .line > span { display: inline-block; animation: rise 640ms cubic-bezier(0.16, 1, 0.3, 1) calc(120ms + var(--i) * 90ms) backwards; }
  @keyframes rise { from { transform: translateY(115%); } }

  .by { position: relative; display: flex; flex-wrap: wrap; column-gap: 10px; margin-top: 8px; padding-right: 36px; font-size: 14.5px; line-height: 20px; }
  .who { font-weight: 650; }
  .from { opacity: 0.86; }
  .heart { position: absolute; right: -6px; top: -5px; width: 32px; height: 32px; padding: 6px; border: 0; background: none; color: inherit; cursor: pointer; transition: scale 260ms cubic-bezier(0.3, 1.8, 0.4, 1); }
  .heart:hover { scale: 1.15; }
  .heart:active { scale: 0.8; }
  .heart svg { display: block; width: 20px; height: 20px; fill: transparent; stroke: currentColor; stroke-width: 1.4; transition: fill 200ms; }
  .heart.liked svg { fill: currentColor; animation: pop 460ms cubic-bezier(0.3, 1.9, 0.4, 1); }
  @keyframes pop { from { scale: 0.3; } }

  .seek { position: relative; height: 28px; margin-top: 12px; cursor: pointer; touch-action: none; outline: none; }
  .seek > * { position: absolute; pointer-events: none; }
  .rail {
    left: 0; right: 0; top: 13px; height: 2px;
    background: color-mix(in oklch, var(--ink) 40%, transparent);
  }
  /* a barline every 30 seconds */
  .rail::before {
    content: "";
    position: absolute;
    inset: -4px 0;
    background: repeating-linear-gradient(90deg, transparent 0 calc(var(--bar) * 100% - 1px), color-mix(in oklch, var(--ink) 45%, transparent) calc(var(--bar) * 100% - 1px) calc(var(--bar) * 100%));
  }
  .fill { left: 0; top: 14px; width: calc(var(--p) * 100%); height: 8px; translate: 0 -50%; background: var(--ink); transition: height 220ms cubic-bezier(0.3, 1.6, 0.4, 1); }
  .head { left: calc(var(--p) * 100%); top: 14px; width: 4px; height: 20px; translate: -50% -50%; background: var(--ink); transition: height 220ms cubic-bezier(0.3, 1.6, 0.4, 1); }
  .seek:hover .fill, .seek.held .fill { height: 14px; }
  .seek:hover .head, .seek.held .head { height: 28px; }
  .seek:focus-visible .head { background: var(--paper); }
  .tip { left: var(--x); top: -20px; translate: -50% 6px; padding: 4px 6px; background: var(--ink); color: var(--paper); font: 600 12px/1 system-ui; font-variant-numeric: tabular-nums; opacity: 0; transition: opacity 140ms, translate 240ms cubic-bezier(0.2, 0.9, 0.2, 1); }
  .seek:hover .tip, .seek.held .tip { opacity: 1; translate: -50% 0; }
  .clock { display: flex; justify-content: space-between; font: 600 12.5px/16px system-ui; font-variant-numeric: tabular-nums; }

  .transport { display: flex; align-items: center; gap: 4px; margin-top: 10px; }
  .play { position: relative; width: 60px; height: 60px; margin-right: 8px; border: 0; border-radius: 50%; background: var(--ink); cursor: pointer; transition: scale 420ms linear(0, 0.4 12%, 1.16 34%, 0.96 56%, 1.02 76%, 1); }
  .play:hover { scale: 1.08; }
  .play:active { scale: 0.92; transition-duration: 90ms; }
  .play:focus-visible { outline: 3px solid var(--paper); outline-offset: 2px; }
  .half { position: absolute; inset: 0; background: var(--paper); transition: clip-path 380ms cubic-bezier(0.3, 1.4, 0.4, 1); }
  .l { clip-path: polygon(38% 29%, 54% 39.5%, 54% 60.5%, 38% 71%); }
  .r { clip-path: polygon(53.5% 39%, 70% 50%, 70% 50%, 53.5% 61%); }
  .l.bars { clip-path: polygon(35% 32%, 45% 32%, 45% 68%, 35% 68%); }
  .r.bars { clip-path: polygon(55% 32%, 65% 32%, 65% 68%, 55% 68%); }

  .ctl { position: relative; width: 36px; height: 36px; padding: 8px; border: 0; background: none; color: var(--ink); cursor: pointer; transition: translate 260ms cubic-bezier(0.3, 1.8, 0.4, 1), background-color 200ms, color 200ms, opacity 160ms; }
  .ctl svg { display: block; width: 20px; height: 20px; fill: currentColor; }
  .ctl svg.line { fill: none; stroke: currentColor; stroke-width: 1.8; }
  .ctl:focus-visible { outline: 2px solid var(--ink); }
  .next:active { translate: 5px 0; }
  .prev:active { translate: -5px 0; }
  .opt { opacity: 0.7; }
  .opt:hover { opacity: 1; }
  .opt.on { opacity: 1; background: var(--ink); color: var(--paper); }
  em { position: absolute; left: 5px; top: 4px; font: 750 10px/1 system-ui; }

  .vol { position: relative; flex: 1; max-width: 120px; height: 26px; margin-left: 12px; cursor: pointer; outline: none; touch-action: none; transition: scale 220ms; }
  .vol > * { position: absolute; inset: 0; pointer-events: none; }
  .vol:hover, .vol.held, .vol:focus-visible { scale: 1 1.18; }
  .pin { background: color-mix(in oklch, var(--ink) 28%, transparent); clip-path: polygon(0 50%, 100% 0, 100% 100%); }
  .loud { background: var(--ink); clip-path: polygon(0 50%, calc(var(--v) * 100%) calc(50% - var(--v) * 50%), calc(var(--v) * 100%) calc(50% + var(--v) * 50%)); }

  .queue header { display: flex; align-items: baseline; justify-content: space-between; height: 40px; padding: 12px 10px 0 0; font-size: 12.5px; }
  .tally { display: inline-block; animation: bump 420ms cubic-bezier(0.3, 1.6, 0.4, 1); }
  @keyframes bump { from { transform: translateY(-9px); opacity: 0; } }
  h3 { margin: 0; font: 700 16px/1.2 system-ui; letter-spacing: -0.01em; }
  ol { flex: 1; min-height: 0; margin: 0; padding: 0 0 10px; list-style: none; overflow-y: auto; scrollbar-width: none; }
  li {
    position: relative;
    display: grid;
    grid-template-columns: 32px minmax(0, 1fr) auto 24px;
    align-items: center;
    column-gap: 10px;
    height: 42px;
    transform: translateY(var(--y));
    cursor: grab;
    touch-action: none;
  }
  .dragging li { transition: transform 220ms cubic-bezier(0.2, 0.9, 0.2, 1); }
  .dragging li.lift { z-index: 3; transition: none; cursor: grabbing; background: var(--ink); color: var(--paper); }
  .thumb { width: 32px; height: 32px; overflow: hidden; pointer-events: none; }
  .what { display: flex; flex-direction: column; min-width: 0; pointer-events: none; transition: translate 260ms cubic-bezier(0.2, 0.9, 0.2, 1); }
  li:hover .what { translate: 3px 0; }
  .what b { font-size: 13.5px; font-weight: 650; line-height: 17px; white-space: nowrap; overflow: hidden; text-overflow: ellipsis; }
  .what small { font-size: 12px; line-height: 15px; opacity: 0.86; white-space: nowrap; overflow: hidden; text-overflow: ellipsis; }
  .len { font-size: 12.5px; font-variant-numeric: tabular-nums; pointer-events: none; }
  .drop { width: 24px; height: 24px; padding: 6px; border: 0; background: none; color: inherit; cursor: pointer; opacity: 0; transition: opacity 140ms, rotate 260ms; }
  .drop svg { display: block; width: 12px; height: 12px; fill: none; stroke: currentColor; stroke-width: 2; }
  li:hover .drop, .drop:focus-visible { opacity: 1; }
  .drop:hover { rotate: 90deg; }

  @media (max-width: 1050px) {
    .poster { --pad: 20px; }
    .poster.stage { --side: 260px; --pad: 32px; }
    .vol { margin-left: 6px; }
    .play { width: 52px; height: 52px; }
    .ctl { width: 32px; height: 32px; padding: 6px; }
  }
  @media (max-height: 700px) {
    .poster { --blk: 226px; --que: 166px; }
    .poster.stage { --blk: 256px; --que: 100%; }
    .block { padding-bottom: 12px; }
    .seek { margin-top: 6px; }
    .transport { margin-top: 4px; }
  }
</style>
