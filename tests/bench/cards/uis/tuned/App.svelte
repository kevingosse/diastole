<script lang="ts">
  import { app } from "host";
  const cards = $derived(Array.from({ length: app.cards }, (_, i) => i));
</script>

<!-- Only opacity and transform move: what browsers and NSH are fastest at. -->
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
  .card { height: 44px; border-radius: 8px; border: 1px solid #353a47; background: linear-gradient(#242833, #1a1d25); padding: 7px; position: relative; }
  .card::before { content: ""; position: absolute; inset: 0; border-radius: 8px; box-shadow: 0 4px 18px #5b8cffb0; opacity: 0.2; animation: glow 1.6s ease-in-out infinite alternate; animation-delay: inherit; z-index: -1; }
  .track { height: 6px; border-radius: 3px; background: #10121a; margin-top: 6px; overflow: hidden; }
  .bar { width: 100%; transform-origin: left; height: 6px; border-radius: 3px; background: linear-gradient(90deg, #5b8cff, #b05bff); animation: move 2.1s cubic-bezier(0.4, 0, 0.2, 1) infinite alternate; }
  @keyframes move { from { transform: scaleX(0.1); } to { transform: scaleX(0.9); } }
  @keyframes glow { from { opacity: 0.2; } to { opacity: 1; } }
</style>
