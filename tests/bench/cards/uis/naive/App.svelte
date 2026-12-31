<script lang="ts">
  import { app } from "host";
  const cards = $derived(Array.from({ length: app.cards }, (_, i) => i));
</script>

<!-- The same look, written the obvious way: the shadow and the width themselves move. -->
<main>
  {#each cards as i (i)}
    <div class="card" style:animation-delay={`${-i * 37}ms`}>
      cpu {((i * 7.3) % 100).toFixed(1)}%
      <div class="track"><div class="bar" style:animation-delay={`${-i * 53}ms`}></div></div>
    </div>
  {/each}
</main>

<style>
  main { isolation: isolate; height: 100vh; background: linear-gradient(#14161c, #0c0d11); display: grid; grid-template-columns: repeat(20, 1fr); gap: 8px; padding: 12px; align-content: start; font: 10px "Segoe UI"; color: #dfe3ec; overflow: hidden; }
  .card { height: 44px; border-radius: 8px; border: 1px solid #353a47; background: linear-gradient(#242833, #1a1d25); padding: 7px; animation: glow 1.6s ease-in-out infinite alternate; }
  .track { height: 6px; border-radius: 3px; background: #10121a; margin-top: 6px; }
  .bar { height: 6px; border-radius: 3px; background: linear-gradient(90deg, #5b8cff, #b05bff); animation: move 2.1s cubic-bezier(0.4, 0, 0.2, 1) infinite alternate; }
  @keyframes move { from { width: 10%; } to { width: 90%; } }
  @keyframes glow { from { box-shadow: 0 1px 4px #5b8cff30; } to { box-shadow: 0 4px 18px #5b8cffb0; } }
</style>
