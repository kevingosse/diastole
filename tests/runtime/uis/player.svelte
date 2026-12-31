<!-- packages/player, written for the kit: shows the app's data, keeps the filter text and a count of UIs so far. The tests
     know where the buttons are. -->
<script lang="ts">
  import { app } from "host";
  import { paint } from "ui";

  let filter = $state(""), generation = $state(0);
  // Lets a test compare what the UI holds with what the app holds.
  let seen = $state.raw<object>({});
  generation += 1;
  $effect(() => {
    const { tracks, playlists, queue, currentId, playing, positionSec, volume, shuffle, repeat } = app;
    seen = { tracks, playlists, queue, currentId, playing, positionSec, volume, shuffle, repeat };
  });

  const current = $derived(app.tracks.find((t) => t.id === app.currentId));
  const found = $derived(app.tracks.filter((t) => (t.title + t.artist).toLowerCase().includes(filter.toLowerCase())));
</script>

<main>
  <h1>{current?.title ?? "Nothing playing"}</h1>
  <p>{current?.artist}</p>
  <button style="left: 24px" onclick={() => (app.playing ? app.pause() : app.play())}>{app.playing ? "Pause" : "Play"}</button>
  <button style="left: 80px" onclick={() => app.next()}>Next</button>
  <span>{app.positionSec.toFixed(1)} s, UI {generation}</span>
  <canvas {@attach paint((g, _, w, h) => {
    g.fillStyle = "white";
    app.spectrum.forEach((v, i) => g.fillRect(i * 10, h - v * h, 8, v * h));
  }, () => app.playing)}></canvas>
  <input bind:value={filter} placeholder="Filter">
  <ul>
    {#each found as track (track.id)}
      <li class={{ current: track.id === app.currentId }} ondblclick={() => app.play(track.id)}>
        <b>{track.title}, {track.artist}</b>
        <i onclick={() => app.toggleLike(track.id)}>{track.liked ? "♥" : "♡"}</i>
      </li>
    {/each}
  </ul>
</main>

<style>
  main { position: relative; height: 100%; background: {{color}}; color: white; font: 14px "Segoe UI", sans-serif; }
  h1, p, button, span, canvas, input, ul { position: absolute; left: 24px; margin: 0; }
  h1 { top: 14px; font-size: 28px; }
  p { top: 56px; }
  button { top: 82px; width: 50px; height: 24px; background: #fff3; color: white; }
  span { top: 84px; left: 140px; }
  canvas { top: 112px; width: 480px; height: 60px; }
  input { top: 180px; width: 300px; height: 24px; background: white; color: black; }
  ul { top: 216px; bottom: 0; right: 24px; padding: 0; overflow: auto; list-style: none; }
  li { display: flex; gap: 12px; padding: 6px 8px; border-radius: 6px; }
  li:hover { background: #fff2; }
  .current { background: #fff3; }
  b { flex: 1; font-weight: normal; }
  i { font-style: normal; }
</style>
