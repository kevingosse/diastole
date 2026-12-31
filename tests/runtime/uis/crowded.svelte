<!-- More detail than the engine's texture has room for: these shapes have edges everywhere. For scenarios/crowded.mjs. -->
<script lang="ts">
  const scribble = (i: number) => {
    let d = "M0 0";
    for (let row = 0; row <= 130; row++) d += `L${row % 2 ? 0 : 1200} ${row * 6 + (i % 5)}`;
    return d + "L1200 800L1200 0Z";
  };
</script>

<h1 class="before">Before</h1>
<svg class="big scribble" viewBox="0 0 1200 800">
  {#each { length: 60 } as _, i}<path d={scribble(i)} fill="#ffffff10" />{/each}
</svg>
<i></i>

<style>
  :global(body) { background: #203040; overflow: hidden; }
  .before { position: absolute; margin: 0; left: 20px; top: 20px; color: #fff; }
  .scribble { position: absolute; width: 1200px; height: 800px; }
  /* Something always moves, so there is always a next frame. */
  i { position: absolute; right: 0; bottom: 0; width: 100px; height: 100px; background: #ff4060; animation: turn 1s linear infinite; }
  @keyframes turn { to { transform: rotate(360deg); } }
</style>
