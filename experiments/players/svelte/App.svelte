<script lang="ts">
  import { app } from "host";
  import type { Track } from "host";
  import { Tween } from "svelte/motion";
  import { cubicInOut, cubicOut, quintOut } from "svelte/easing";
  import { fade, fly } from "svelte/transition";
  import { flip } from "svelte/animate";
  import Cover from "./Cover.svelte";
  import Poster from "./Poster.svelte";
  import Strip from "./Strip.svelte";
  import TrackList from "./TrackList.svelte";
  import Wheel from "./Wheel.svelte";
  import { paint } from "ui";

  type Album = { name: string; artist: string; year: number; genre: string; hue: number; seed: number; tracks: Track[] };
  type View = "albums" | "album" | "songs" | "liked" | "playlist";

  // The app's hues are HSL hues; colours here are OKLCH. Every 30 degrees of HSL, in OKLCH degrees.
  const STOPS = [29, 55, 110, 132, 142, 151, 195, 254, 264, 293, 328, 367, 389];
  function okHue(hsl: number): number {
    const k = (((hsl % 360) + 360) % 360) / 30;
    const i = Math.floor(k);
    return STOPS[i] + (STOPS[i + 1] - STOPS[i]) * (k - i);
  }

  let view = $state<View>("albums");
  let which = $state("");
  let query = $state("");
  let typing = $state(false);
  let stage = $state(false);
  let mode = $state(0);

  // On the first frame every CSS transition would start from the unstyled look; hold them back briefly.
  let mainW = $state(632);
  let ready = $state(false);
  $effect(() => {
    const id = setTimeout(() => (ready = true), 60);
    return () => clearTimeout(id);
  });

  const albums = $derived.by(() => {
    const out: Album[] = [];
    for (const t of app.tracks) {
      const hit = out.find((a) => a.name === t.album);
      if (hit) hit.tracks.push(t);
      else out.push({ name: t.album, artist: t.artist, year: t.year, genre: t.genre, hue: t.hue, seed: out.length, tracks: [t] });
    }
    return out;
  });
  // The playing album always hangs fourth: three small, then one large with two beside it.
  const wall = $derived.by(() => {
    const now = albums.find((a) => a.name === current?.album);
    if (!now) return albums;
    const rest = albums.filter((a) => a !== now);
    return [...rest.slice(0, 3), now, ...rest.slice(3)];
  });
  const seedOf = (name: string) => albums.find((a) => a.name === name)?.seed ?? 0;

  const current = $derived(app.tracks.find((t) => t.id === app.currentId));
  const album = $derived(albums.find((a) => a.name === which));
  const playlist = $derived(app.playlists.find((p) => p.id === which));
  const liked = $derived(app.tracks.filter((t) => t.liked));
  const minutes = $derived(Math.round(app.tracks.reduce((s, t) => s + t.durationSec, 0) / 60));

  // The whole window is printed on the current track's stock. Turn the wheel the short way round.
  const hue = new Tween(312, { duration: 900, easing: cubicInOut });
  $effect(() => {
    const goal = okHue(current?.hue ?? 286);
    const at = hue.target;
    const step = ((((goal - at) % 360) + 540) % 360) - 180;
    if (Math.abs(step) > 0.01) hue.target = at + step;
  });

  const needle = $derived(query.trim().toLowerCase());
  const found = $derived(
    needle === "" ? [] : app.tracks.filter((t) => [t.title, t.artist, t.album, t.genre].some((s) => s.toLowerCase().includes(needle))),
  );

  const page = $derived.by(() => {
    if (needle !== "") return { key: "search", title: "Found", note: found.length === 1 ? "1 song" : `${found.length} songs`, tracks: found };
    if (view === "songs") return { key: "songs", title: "Songs", note: `${app.tracks.length} songs, ${minutes} minutes`, tracks: app.tracks };
    if (view === "liked") return { key: "liked", title: "Liked", note: liked.length === 1 ? "1 song" : `${liked.length} songs`, tracks: liked };
    if (view === "playlist" && playlist) {
      const list = playlist.trackIds.map((id) => app.tracks.find((t) => t.id === id)).filter((t) => t !== undefined);
      return { key: playlist.id, title: playlist.name, note: playlist.description, tracks: list };
    }
    return { key: "albums", title: "Albums", note: "", tracks: [] };
  });
  const screen = $derived(needle === "" && view === "album" && album ? `album:${album.name}` : page.key);
  const siblings = $derived(album ? albums.filter((a) => a.artist === album.artist && a.name !== album.name) : []);

  function go(next: View, arg = "") {
    view = next;
    which = arg;
    query = "";
  }
  /** Play the first, put the others next in line. */
  function playAll(list: Track[]) {
    if (list.length === 0) return;
    app.play(list[0].id);
    for (let i = 1; i < list.length; i++) {
      app.enqueue(list[i].id);
      app.moveInQueue(app.queue.length - 1, i - 1);
    }
  }

  /** Covers unroll from the top edge, like a poster going up. */
  function unroll(_node: Element, { delay = 0 }: { delay?: number }) {
    return { delay, duration: 720, easing: quintOut, css: (t: number) => `clip-path: inset(0 0 ${(1 - t) * 100}% 0)` };
  }

  const nav = $derived([
    { key: "albums" as View, label: "Albums", count: albums.length },
    { key: "songs" as View, label: "Songs", count: app.tracks.length },
    { key: "liked" as View, label: "Liked", count: liked.length },
  ]);
  const slot = $derived(view === "playlist" ? 3 + app.playlists.findIndex((p) => p.id === which) : view === "liked" ? 2 : view === "songs" ? 1 : 0);

  // The mark: two arcs that open with the beat.
  let tint = 0;
  let live = false;
  $effect(() => {
    tint = hue.current;
    live = app.playing;
  });
  let logoT = 0;
  let spin = 0;
  let beat = 0;
  function mark(g: CanvasRenderingContext2D, t: number, w: number, h: number) {
    const dt = Math.min(0.25, Math.max(0, t - logoT));
    logoT = t;
    beat += ((live ? app.spectrum[3] : 0) - beat) * (1 - Math.exp(-dt * 9));
    if (live) spin += dt * 0.9;
    g.clearRect(0, 0, w, h);
    g.strokeStyle = `oklch(0.2 0.045 ${tint})`;
    g.lineWidth = w * 0.16;
    g.beginPath();
    g.arc(w / 2, h / 2, w * 0.4, spin, spin + 2 + beat * 3);
    g.stroke();
    g.beginPath();
    g.arc(w / 2, h / 2, w * 0.17, -spin * 1.7, -spin * 1.7 + 2.4 + beat * 3);
    g.stroke();
  }

  function onkeydown(e: KeyboardEvent) {
    if (e.key === "Escape") {
      if (query !== "") query = "";
      else if (stage) stage = false;
      else if (view === "album") go("albums");
      return;
    }
    if (typing) return;
    if (e.key === " ") {
      e.preventDefault();
      if (app.playing) app.pause();
      else app.play();
    } else if (e.key === "ArrowRight") app.seek(Math.min((current?.durationSec ?? 0) - 1, app.positionSec + 5));
    else if (e.key === "ArrowLeft") app.seek(Math.max(0, app.positionSec - 5));
    else if (e.key === "f") stage = !stage;
  }
</script>

<svelte:window {onkeydown} />

<div class={["app", { stage, ready }]} style:--h={hue.current}>
  <nav>
    <div class="mark"><canvas {@attach paint(mark)}></canvas><span>ostinato</span></div>

    <div class="links">
      <span class={["tab", { off: needle !== "" }]} style:top={`${slot * 36 + (slot > 2 ? 52 : 0)}px`}></span>
      {#each nav as n (n.key)}
        <button class={{ on: needle === "" && (view === n.key || (view === "album" && n.key === "albums")) }} onclick={() => go(n.key)}>{n.label}<i>{n.count}</i></button>
      {/each}
      <h4>Playlists</h4>
      {#each app.playlists as p (p.id)}
        <button class={{ on: needle === "" && view === "playlist" && which === p.id }} style:--c={okHue(p.hue)} onclick={() => go("playlist", p.id)}><u></u><span class="pl">{p.name}</span><i>{p.trackIds.length}</i></button>
      {/each}
    </div>
    <div class="dial"><Wheel {okHue} /></div>
  </nav>

  <main bind:clientWidth={mainW} style:--fs={`${Math.min(72, (mainW - 172) / (page.title.length * 0.471))}px`}>
    <label class={["search", { wide: typing || query !== "" }]}>
      <svg viewBox="0 0 20 20"><circle cx="8.5" cy="8.5" r="5.5" /><path d="M12.8 12.8L18 18" /></svg>
      <input type="text" placeholder="Search" bind:value={query} onfocus={() => (typing = true)} onblur={() => (typing = false)} />
    </label>

    {#key screen}
      <div class="page" in:fade={{ duration: 200, delay: 90 }} out:fade={{ duration: 90 }}>
        {#if screen === "albums"}
          <h1><span>Albums</span></h1>
          <div class="wall">
            {#each wall as a, i (a.name)}
              {const now = $derived(current?.album === a.name)}
              <div class={["card", "sleeve", { now }]} style:--i={i} animate:flip={{ duration: 700, easing: cubicOut }}>
                <button class="open" in:unroll|global={{ delay: i * 45 }} aria-label={`Open ${a.name}`} onclick={() => go("album", a.name)}><Cover hue={a.hue} genre={a.genre} seed={a.seed} /></button>
                <button class="go" aria-label={`Play ${a.name}`} onclick={() => (now && app.playing ? app.pause() : now ? app.play() : playAll(a.tracks))}>
                  <svg viewBox="0 0 20 20"><path d={now && app.playing ? "M5 4H9V16H5ZM11 4H15V16H11Z" : "M6 3L17 10L6 17Z"} /></svg>
                </button>
                <p><b>{a.name}</b><small>{a.artist}</small></p>
              </div>
            {/each}
          </div>
        {:else if album && needle === "" && view === "album"}
          <button class="back" onclick={() => go("albums")}><svg viewBox="0 0 20 20"><path d="M12 4L6 10L12 16" /></svg>Albums</button>
          <div class="scroll">
            <header class="hero">
              <div class="big sleeve"><Cover hue={album.hue} genre={album.genre} seed={album.seed} /></div>
              <div class="about">
                <h1><span>{album.name}</span></h1>
                <p>{album.artist}</p>
                <p class="dim">{album.genre}, {album.year}</p>
                <button class="cta" onclick={() => playAll(album.tracks)}><svg viewBox="0 0 20 20"><path d="M5 3L17 10L5 17Z" /></svg>Play album</button>
              </div>
            </header>
            <TrackList tracks={album.tracks} {seedOf} plain />
            {#if siblings.length}
              <h5>Also by {album.artist}</h5>
              <div class="wall few">
                {#each siblings as a, i (a.name)}
                  <div class="card sleeve" style:--i={i}>
                    <button class="open" in:unroll|global={{ delay: i * 45 }} aria-label={`Open ${a.name}`} onclick={() => go("album", a.name)}><Cover hue={a.hue} genre={a.genre} seed={a.seed} /></button>
                    <p><b>{a.name}</b><small>{a.year}</small></p>
                  </div>
                {/each}
              </div>
            {/if}
          </div>
        {:else}
          <h1><span>{page.title}</span></h1>
          <div class="sub">
            <p>{page.note}</p>
            {#if page.tracks.length}<button class="cta" onclick={() => playAll(page.tracks)}><svg viewBox="0 0 20 20"><path d="M5 3L17 10L5 17Z" /></svg>Play all</button>{/if}
          </div>
          {#if page.tracks.length}
            <Strip tracks={page.tracks} {okHue} />
            <div class="scroll list"><TrackList tracks={page.tracks} {seedOf} sortable={view === "songs" || needle !== ""} /></div>
          {:else}
            <p class="none" in:fly={{ y: 12, duration: 300 }}>{needle === "" ? "Songs you like will hang here. Press the heart on any row." : `Nothing matches “${query}”. Try an artist, an album or a genre.`}</p>
          {/if}
        {/if}
      </div>
    {/key}
  </main>

  <Poster hue={hue.current} {seedOf} bind:stage bind:mode />
</div>

<style>
  .app {
    --lift: max(0, cos((var(--h) - 100) * 1deg));
    --stock: oklch(0.86 calc(0.075 + 0.02 * var(--lift)) var(--h));
    --poster: oklch(calc(0.66 + 0.15 * var(--lift)) 0.19 var(--h));
    --poster-low: oklch(calc(0.61 + 0.15 * var(--lift)) 0.185 var(--h));
    --ink: oklch(0.2 0.045 var(--h));
    --paper: oklch(0.975 0.015 var(--h));
    --posterw: 372px;
    --navw: 196px;
    position: relative;
    height: 100vh;
    overflow: hidden;
    background: var(--stock);
    color: var(--ink);
    font: 400 15px/1.35 system-ui;
    user-select: none;
  }

  .app:not(.ready) :global(*) { transition: none !important; }

  nav, main { position: absolute; top: 0; bottom: 0; transition: translate 760ms cubic-bezier(0.7, 0, 0.15, 1); }
  .stage nav { translate: -60px 0; }
  .stage main { translate: -160px 0; }
  nav { left: 0; width: var(--navw); padding: 22px 0; }
  main { left: var(--navw); right: var(--posterw); }

  .mark { display: flex; align-items: center; gap: 9px; height: 40px; padding-left: 22px; font-size: 21px; font-weight: 750; letter-spacing: -0.045em; }
  .mark canvas { width: 30px; height: 30px; }
  .dial { position: absolute; left: 22px; bottom: 24px; width: 152px; }
  .pl { min-width: 0; padding: 4px 6px 4px 0; overflow: hidden; text-overflow: ellipsis; white-space: nowrap; }


  .links { position: relative; margin-top: 44px; }
  .links button { position: relative; display: flex; align-items: center; width: 100%; height: 36px; padding: 0 16px 0 24px; border: 0; background: none; color: inherit; font: 600 15.5px/1 system-ui; letter-spacing: -0.01em; text-align: left; cursor: pointer; transition: color 260ms, padding 300ms cubic-bezier(0.2, 0.9, 0.2, 1); }
  .links button:not(.on):hover { padding-left: 30px; }
  .links button.on { color: var(--paper); }
  .links button:focus-visible { outline: 2px solid var(--ink); outline-offset: -3px; }
  .links i { margin-left: auto; font: 500 12.5px/1 system-ui; opacity: 0.65; font-variant-numeric: tabular-nums; }
  .links u { width: 12px; height: 12px; margin-right: 10px; background: oklch(calc(0.64 + 0.17 * max(0, cos((var(--c) - 100) * 1deg))) 0.19 var(--c)); transition: border-radius 300ms, scale 300ms cubic-bezier(0.3, 1.7, 0.4, 1); }
  .links button:hover u, .links button.on u { border-radius: 50%; scale: 1.15; }
  .tab { position: absolute; left: 0; right: 0; height: 36px; background: var(--ink); transition: top 460ms cubic-bezier(0.3, 1.25, 0.35, 1), translate 320ms cubic-bezier(0.7, 0, 0.15, 1); }
  .tab.off { translate: -100% 0; }
  h4 { height: 52px; margin: 0; padding: 26px 0 0 24px; font: 500 12.5px/1 system-ui; opacity: 0.7; }

  .search { position: absolute; z-index: 3; top: 34px; right: 26px; display: flex; align-items: center; gap: 8px; width: 104px; height: 34px; border-bottom: 2px solid var(--ink); cursor: text; transition: width 420ms cubic-bezier(0.2, 0.9, 0.2, 1); }
  .search.wide { width: 200px; background: var(--stock); }
  .search svg { flex: none; width: 17px; height: 17px; fill: none; stroke: var(--ink); stroke-width: 2; }
  input { min-width: 0; flex: 1; padding: 0; border: 0; outline: none; background: none; color: var(--ink); font: 500 15px/1 system-ui; }
  input::placeholder { color: color-mix(in oklch, var(--ink) 65%, transparent); }

  .page { position: absolute; inset: 0; display: flex; flex-direction: column; padding: 18px 26px 0 24px; }
  h1 { margin: 0 0 -8px -4px; padding-bottom: 8px; flex: none; overflow: hidden; font: 750 var(--fs)/80px system-ui; letter-spacing: -0.05em; white-space: nowrap; }
  h1 span { display: inline-block; animation: rise 620ms cubic-bezier(0.16, 1, 0.3, 1) backwards; }
  @keyframes rise { from { transform: translateY(100%); } }

  .wall { flex: 1; min-height: 0; margin: 10px -12px 0 0; padding: 0 12px 28px 0; overflow-y: auto; display: grid; grid-template-columns: repeat(auto-fill, minmax(164px, 1fr)); grid-auto-flow: dense; align-content: start; gap: 18px 16px; scrollbar-width: none; }
  .card { position: relative; }
  .card.now { grid-column: span 2; grid-row: span 2; }
  .open { display: block; width: 100%; aspect-ratio: 1; padding: 0; border: 0; overflow: hidden; background: none; cursor: pointer; }
  .open:focus-visible { outline: 3px solid var(--ink); outline-offset: 3px; }
  @keyframes unroll { from { clip-path: inset(0 0 100% 0); } to { clip-path: inset(0 0 0 0); } }
  .card p { display: flex; flex-direction: column; margin: 7px 0 0; line-height: 18px; }
  .card b { font-weight: 650; font-size: 14.5px; letter-spacing: -0.01em; white-space: nowrap; overflow: hidden; text-overflow: ellipsis; }
  .card small { font-size: 13px; opacity: 0.75; }
  .go { position: absolute; right: 10px; top: 10px; width: 40px; height: 40px; padding: 11px; border: 0; border-radius: 50%; background: var(--ink); color: var(--paper); box-shadow: 0 0 0 3px var(--paper); cursor: pointer; opacity: 0; scale: 0.5; transition: opacity 140ms, scale 420ms linear(0, 0.4 12%, 1.16 34%, 0.96 56%, 1.02 76%, 1); }
  .card:hover .go, .go:focus-visible, .now .go { opacity: 1; scale: 1; }
  .go:hover { scale: 1.12; }
  .go svg, .cta svg { display: block; width: 18px; height: 18px; fill: currentColor; }

  .scroll { flex: 1; min-height: 0; margin: 0 -12px 0 0; padding: 0 12px 28px 0; overflow-y: auto; scrollbar-width: none; }
  .scroll.list { margin-top: 10px; }
  .sub { display: flex; align-items: center; justify-content: space-between; gap: 16px; margin: 4px 0 16px; }
  .sub p { margin: 0; font-size: 15.5px; }
  .cta { display: inline-flex; align-items: center; gap: 8px; height: 36px; padding: 0 16px 0 12px; border: 0; background: var(--ink); color: var(--paper); font: 650 14px/1 system-ui; white-space: nowrap; cursor: pointer; transition: padding 300ms cubic-bezier(0.3, 1.6, 0.4, 1); }
  .cta:hover { padding: 0 20px 0 16px; }
  .cta:active { scale: 0.96; }
  .cta:focus-visible { outline: 2px solid var(--ink); outline-offset: 2px; }
  .cta svg { width: 14px; height: 14px; }

  .back { align-self: flex-start; display: flex; align-items: center; gap: 4px; height: 34px; margin: 16px 0 22px -4px; padding: 0; border: 0; background: none; color: inherit; font: 600 15px/1 system-ui; cursor: pointer; }
  .back svg { width: 18px; height: 18px; fill: none; stroke: currentColor; stroke-width: 2.4; transition: translate 260ms cubic-bezier(0.3, 1.7, 0.4, 1); }
  .back:hover svg { translate: -4px 0; }
  .hero { display: flex; align-items: flex-end; gap: 24px; margin-bottom: 24px; }
  .big { flex: none; width: 232px; height: 232px; overflow: hidden; animation: unroll 720ms cubic-bezier(0.16, 1, 0.3, 1) backwards; }
  .about { min-width: 0; }
  .about h1 { font-size: 50px; line-height: 1; white-space: normal; padding-bottom: 6px; margin-bottom: 8px; }
  .about p { margin: 0; font-weight: 600; font-size: 16px; }
  .about .dim { font-weight: 400; margin-bottom: 18px; }
  h5 { margin: 34px 0 0; font: 700 18px/1.2 system-ui; letter-spacing: -0.02em; }
  .none { margin: 40px 0; max-width: 340px; font-size: 17px; }

  @media (max-width: 1050px) {
    .app { --posterw: 300px; --navw: 166px; }
    .mark { padding-left: 16px; font-size: 18px; }
    .links button { padding-left: 18px; padding-right: 12px; font-size: 14.5px; }
    .links button:not(.on):hover { padding-left: 23px; }
    h4 { padding-left: 18px; }
    .page { padding: 18px 20px 0 18px; }
    .search { right: 20px; }
    h1 { font-size: min(54px, var(--fs)); line-height: 60px; }
    .wall { grid-template-columns: repeat(3, minmax(0, 1fr)); gap: 14px 12px; }
    .links button { font-size: 14px; }
    .links u { margin-right: 8px; }
    .dial { left: 22px; bottom: 18px; width: 120px; }
    .big { width: 160px; height: 160px; }
    .about h1 { font-size: 33px; }
  }
</style>
