<script lang="ts">
  import { app } from "host";
</script>

<main>
  <h1>Music</h1>
  {#each app.tracks as track (track.id)}
    <p>{track.title}, {track.artist} <button onclick={() => app.play(track.id)}>Play</button></p>
  {/each}
</main>

<style>
  main { height: 100%; overflow: auto; padding: 16px; background: white; color: black; }
  h1 { font-size: 20px; }
</style>
