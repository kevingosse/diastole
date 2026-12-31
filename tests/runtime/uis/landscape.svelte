<!-- More large shapes than fit into the engine's texture when each is kept as a whole, for scenarios/large-shapes.mjs. -->
<script lang="ts">
  const ridge = (i: number) => {
    let d = "M0 800";
    for (let x = 0; x <= 1200; x += 25) d += `L${x} ${(40 + i * 46 + 34 * Math.sin(x / (70 + i * 13) + i * 1.7) + 9 * Math.sin(x / 19 + i)).toFixed(1)}`;
    return d + "L1200 800Z";
  };
  const color = (i: number) => `oklch(${0.8 - i * 0.045} ${0.06 + i * 0.006} ${250 - i * 9})`;
</script>

<svg viewBox="0 0 1200 800">
  <defs><linearGradient id="fire" x1="0" y1="1" x2="1" y2="0"><stop offset="0" stop-color="#ffd040" /><stop offset="1" stop-color="#f04070" /></linearGradient></defs>
  {#each { length: 16 } as _, i}<path d={ridge(i)} fill={color(i)} opacity={i % 3 === 2 ? 0.8 : 1} />{/each}
  <!-- Thin and high: next to each other they need hardly any room -->
  {#each { length: 12 } as _, i}<path d={`M${40 + i * 30} 10l${3 + i} ${700 + i * 7}h3l${-3 - i} ${-700 - i * 7}z`} fill="#102030" />{/each}
  <!-- Wide strokes, which the graphics card draws -->
  <path d="M620 560A220 220 0 1 1 1000 560" class="ring" />
  <path d="M620 560A220 220 0 0 1 930 240" class="ring fire" />
  <path d="M430 780L700 640L760 760L1180 600" class="way" />
  <rect x="1040.5" y="40.5" width="130" height="500" rx="65" transform="rotate(4 1105 290)" fill="#20304080" />
</svg>
<b>Aa</b>

<style>
  :global(body) { background: #c8e0f0; overflow: hidden; }
  svg { position: absolute; width: 1200px; height: 800px; }
  .ring { fill: none; stroke: #ffffff60; stroke-width: 44; stroke-linecap: round; }
  .fire { stroke: url(#fire); }
  .way { fill: none; stroke: #fff; stroke-width: 5; stroke-dasharray: 40 14; stroke-linejoin: round; }
  b { position: absolute; left: 420px; top: 300px; font: 700 340px/1 Georgia, serif; color: #fff8; }
</style>
