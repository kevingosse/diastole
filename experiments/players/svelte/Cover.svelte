<script lang="ts">
  // The app's hues are HSL hues; colours here are OKLCH. Every 30 degrees of HSL, in OKLCH degrees.
  // (App.svelte has the same function: a component cannot export a helper to its siblings.)
  const STOPS = [29, 55, 110, 132, 142, 151, 195, 254, 264, 293, 328, 367, 389];
  function okHue(hsl: number): number {
    const k = (((hsl % 360) + 360) % 360) / 30;
    const i = Math.floor(k);
    return STOPS[i] + (STOPS[i + 1] - STOPS[i]) * (k - i);
  }

  /** A generated sleeve: the genre picks the composition, the hue picks the inks. */
  let { hue, genre, seed = 0 }: { hue: number; genre: string; seed?: number } = $props();
  const h = $derived(okHue(hue));
  const alt = $derived(seed > 6);

  const RINGS = ["k", "p", "g", "k", "a", "p"];
  const TILES = ["k", "a", "p", "p", "k", "a", "a", "p", "k"];
  const grid = $derived(
    Array.from({ length: 36 }, (_, i) => {
      const x = i % 6;
      const y = Math.floor(i / 6);
      const v = 0.5 + 0.5 * Math.sin(alt ? x * 1.1 - y * 0.5 + 1 : (x - 2.5) * (y - 2.5) * 0.42 + 1.2);
      return { i, x: 12.5 + x * 15, y: 12.5 + y * 15, r: 1.4 + 5.6 * v, tone: (x * 5 + y * 3) % 11 === 4 ? "a" : (x + y * 4) % 13 === 2 ? "p" : "g" };
    }),
  );
  const BARS = [
    { x: 6, y: 0, w: 9, h: 62, c: "p" },
    { x: 19, y: 22, w: 9, h: 78, c: "g" },
    { x: 32, y: 0, w: 5, h: 40, c: "a" },
    { x: 41, y: 34, w: 14, h: 66, c: "g" },
    { x: 59, y: 0, w: 5, h: 78, c: "p" },
    { x: 68, y: 12, w: 9, h: 46, c: "g" },
    { x: 81, y: 48, w: 13, h: 52, c: "a" },
  ];
  const WEDGES = [
    { x: 8, w: 2, c: "k" },
    { x: 16, w: 4, c: "k" },
    { x: 27, w: 7, c: "p" },
    { x: 42, w: 11, c: "k" },
    { x: 62, w: 16, c: "k" },
    { x: 88, w: 24, c: "a" },
    { x: 124, w: 34, c: "k" },
  ];
</script>

<svg viewBox="0 0 100 100" preserveAspectRatio="xMidYMid slice" style:--c={h} aria-hidden="true">
  {#if genre === "Ambient"}
    <rect width="100" height="100" class="g" />
    {#each RINGS as tone, i (i)}
      <circle class={["ring", tone]} cx={alt ? 22 : 50} cy={alt ? 40 : 100} r={92 - i * 16} style:--i={i} />
    {/each}
  {:else if genre === "Electronic"}
    <rect width="100" height="100" class={alt ? "p" : "k"} />
    {#each grid as d (d.i)}
      {#if alt}
        <rect class={["dot", d.tone === "p" ? "k" : d.tone]} x={d.x - d.r} y={d.y - d.r} width={d.r * 2} height={d.r * 2} style:--i={d.i % 6} />
      {:else}
        <circle class={["dot", d.tone]} cx={d.x} cy={d.y} r={d.r} style:--i={d.i % 6} />
      {/if}
    {/each}
  {:else if genre === "Indie"}
    <rect width="100" height="100" class="g" />
    {#each TILES as tone, i (i)}
      <g transform={`translate(${(i % 3) * 33.4} ${Math.floor(i / 3) * 33.4})`}>
        <path class={["tile", tone]} d="M0 0H33.4A33.4 33.4 0 0 1 0 33.4Z" style:--r={alt ? (i * 3 + 1) % 4 : (i * i) % 4} style:--i={i} />
      </g>
    {/each}
  {:else if genre === "Folk"}
    <rect width="100" height="100" class={alt ? "k" : "p"} />
    {#if alt}
      {#each [0, 1, 2, 3, 4, 5, 6, 7] as i (i)}
        <path class={["petal", i % 4 === 1 ? "a" : i % 2 ? "p" : "g"]} d="M50 50C67 34 67 16 50 3C33 16 33 34 50 50Z" style:--r={i} />
      {/each}
    {:else}
      {#each [-6, 14, 34, 54, 74, 94, 114] as y, i (i)}
        <path class={["river", i % 3 === 0 ? "sg" : i % 3 === 1 ? "sk" : "sa"]} d={`M-12 ${y}C24 ${y - 46} 66 ${y + 46} 112 ${y - 8}`} style:--i={i} />
      {/each}
    {/if}
  {:else if genre === "Rock"}
    <rect width="100" height="100" class="g" />
    <g transform={alt ? "translate(-4 0) skewX(-32)" : "translate(104 0) scale(-1 1) skewX(-32)"}>
      {#each WEDGES as b, i (i)}
        <rect class={["wedge", b.c]} x={b.x} y="-6" width={b.w} height="112" style:--i={i} />
      {/each}
    </g>
  {:else if genre === "Pop"}
    <rect width="100" height="100" class="p" />
    <g class="orbit">
      <circle class="mul g" cx="38" cy="36" r="29" />
      <circle class="mul a" cx="65" cy="46" r="29" />
      <circle class="mul s" cx="44" cy="66" r="29" />
    </g>
  {:else}
    <rect width="100" height="100" class="k" />
    {#each BARS as b, i (i)}
      <rect class={["key", b.c]} x={b.x} y={b.y} width={b.w} height={b.h} style:--i={i} />
    {/each}
  {/if}
</svg>

<style>
  svg {
    --lift: max(0, cos((var(--c) - 100) * 1deg));
    display: block;
    width: 100%;
    height: 100%;
    --g: oklch(calc(0.64 + 0.17 * var(--lift)) 0.19 var(--c));
    --k: oklch(0.2 0.045 var(--c));
    --p: oklch(0.965 0.018 var(--c));
    --a: oklch(calc(0.7 + 0.16 * max(0, cos((var(--c) + 40) * 1deg))) 0.17 calc(var(--c) + 140));
  }
  .g { fill: var(--g); }
  .k { fill: var(--k); }
  .p { fill: var(--p); }
  .a { fill: var(--a); }
  .s { fill: oklch(0.72 0.17 calc(var(--c) + 250)); }
  .sg, .sk, .sa { fill: none; stroke-width: 11; }
  .sg { stroke: var(--g); }
  .sk { stroke: var(--k); }
  .sa { stroke: var(--a); }
  .mul { mix-blend-mode: multiply; }

  .ring, .dot, .tile, .petal, .river, .wedge, .key, .orbit {
    transition: transform 700ms cubic-bezier(0.3, 1.5, 0.4, 1) calc(var(--i, 0) * 28ms);
  }
  .ring, .dot { transform-box: fill-box; transform-origin: center; }
  .tile { transform-origin: 16.7px 16.7px; transform: rotate(calc(var(--r) * 90deg)); }
  .petal { transform-origin: 50px 50px; transform: rotate(calc(var(--r) * 45deg)); }
  .orbit { transform-origin: 50px 50px; }

  /* The sleeve wakes up when whatever holds it is hovered. */
  :global(.sleeve:hover) .ring { transform: scale(calc(1.05 + var(--i) * 0.035)); }
  :global(.sleeve:hover) .dot { transform: scale(1.32); }
  :global(.sleeve:hover) .tile { transform: rotate(calc(var(--r) * 90deg + 90deg)); }
  :global(.sleeve:hover) .petal { transform: rotate(calc(var(--r) * 45deg + 45deg)); }
  :global(.sleeve:hover) .river { transform: translateY(-20px); }
  :global(.sleeve:hover) .wedge { transform: translateX(calc(var(--i) * -2px)); }
  :global(.sleeve:hover) .key { transform: translateY(calc((var(--i) - 3) * 5px)); }
  :global(.sleeve:hover) .orbit { transform: rotate(120deg); }
</style>
