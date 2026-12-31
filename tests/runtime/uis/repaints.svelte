<!-- Things of all kinds that change their looks at random, and what's around them does, too. For scenarios/repaints.mjs, which
     checks whether the engine paints enough of the window again. -->
<script lang="ts">
  import { paint } from "ui";
  import { onMount } from "svelte";

  const kinds = ["box", "shadow", "inset", "outlined", "filtered", "blurred", "glass", "blended", "masked", "polygon", "deep", "words", "glowing", "hue", "badge", "tilted"];
  const looks = ["", "", "", "translate: 9px 6px", "opacity: 0.5", "filter: blur(3px)", "filter: drop-shadow(8px 8px 3px #000)", "border-radius: 4px", "visibility: hidden", "display: none", "rotate: 20deg", "scale: 1.3",
    "background: #e0a", "width: 50px", "box-shadow: 0 0 20px #f00", "overflow: visible", "overflow: hidden", "mix-blend-mode: multiply", "clip-path: circle(20px)", "outline: 5px solid #f00",
    "transform: perspective(200px) rotateY(40deg)", "backdrop-filter: blur(4px)", "mask: linear-gradient(#000, transparent)", "color: #f00", "margin-left: 12px", "transition: all 0.4s; translate: -8px 4px",
    "transition: all 0.4s; opacity: 0.3; border-radius: 20px", "position: relative; z-index: 2; top: 6px"];
  const count = 48;
  const look = $state<string[]>(Array(2 * count).fill(""));
  let r = 11;
  const below = (n: number) => { r = r * 48271 % 2147483647; return r % n; };
  onMount(() => {
    const timer = setInterval(() => { for (let k = below(3); k >= 0; k--) look[below(2 * count)] = looks[below(looks.length)]!; }, 40);
    return () => clearInterval(timer);
  });
  const draw = (g: CanvasRenderingContext2D) => {
    g.shadowColor = "#000a"; g.shadowBlur = 6; g.shadowOffsetX = 5; g.fillStyle = "#26d"; g.beginPath(); g.arc(30, 25, 16, 0, 7); g.fill();
    g.globalCompositeOperation = "lighter"; g.fillStyle = "#a40"; g.fillRect(25, 10, 40, 20);
  };
</script>

<main>
  {#each { length: count } as _, i}
    <section>
      <div class="around a{i % 5}" style={look[count + i]}>
        {#if i % 12 === 5}
          <canvas style={look[i]} {@attach paint(draw)}></canvas>
        {:else if i % 12 === 11}
          <svg viewBox="0 0 70 50" style={look[i]}><g class="filtered" opacity="0.8"><circle cx="24" cy="24" r="16" fill="#2a7" /><rect x="24" y="16" width="30" height="20" fill="#a26" /></g></svg>
        {:else}
          <div class="thing {kinds[(i * 5) % kinds.length]}" style={look[i]}>Ab {i}</div>
        {/if}
      </div>
    </section>
  {/each}
</main>

<style>
  :global(body) { background: #dde4ea; overflow: hidden; font: 15px "Segoe UI"; }
  main { display: grid; grid-template-columns: repeat(8, 150px); grid-auto-rows: 133px; }
  section { display: grid; place-items: center; }
  section:nth-child(3n) { overflow: hidden; }
  section:nth-child(4n) { background: repeating-linear-gradient(90deg, #246 0 6px, #fff 6px 12px); }
  .around { display: grid; place-items: center; }
  .a1 { overflow: hidden; border-radius: 24px; background: #fff; width: 90px; height: 60px; }
  .a2 { rotate: 25deg; overflow: hidden; background: #fff; }
  .a3 { opacity: 0.7; }
  .a4 { clip-path: circle(34px); background: #ffc; }
  .thing, svg, canvas { box-sizing: border-box; width: 70px; height: 50px; }
  .thing { background: linear-gradient(120deg, #fd4, #f43); }
  .shadow { box-shadow: 6px 8px 9px 2px #0008; border-radius: 9px; }
  .inset { box-shadow: inset 5px 8px 9px #0009; border-radius: 14px; }
  .outlined { border: 3px dashed #26d; outline: 2px solid #26d; outline-offset: 5px; }
  .filtered { filter: drop-shadow(6px 8px 3px #000); }
  .blurred { filter: blur(4px); }
  .glass { backdrop-filter: blur(4px); background: #fff4; border-radius: 12px; }
  .blended { mix-blend-mode: multiply; border-radius: 50%; }
  .masked { mask: radial-gradient(circle, #000 40%, transparent 70%); }
  .polygon { clip-path: polygon(50% 0, 100% 60%, 70% 100%, 10% 80%); }
  .deep { transform: perspective(160px) rotateY(38deg) rotateX(12deg); }
  .words { background: none; font: 700 26px "Segoe UI"; text-decoration: underline wavy #f43; }
  .glowing { background: none; font: 700 26px "Segoe UI"; text-shadow: 0 0 6px #26d, 3px 4px 0 #a26; }
  .hue { filter: hue-rotate(80deg); border-radius: 12px; }
  .badge { position: relative; }
  .badge::after { content: "9"; position: absolute; right: -8px; top: -8px; width: 20px; height: 20px; border-radius: 50%; background: #f43; color: #fff; text-align: center; }
  .tilted { rotate: 33deg; border-radius: 9px; }
</style>
