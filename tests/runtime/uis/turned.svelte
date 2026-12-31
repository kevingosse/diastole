<!-- Shadows and blurs in elements that are turned, scaled or mirrored: they belong to the element, so they turn with it.
     For scenarios/turned.mjs, which compares cell by cell. -->
<script lang="ts">
  import { paint } from "ui";
</script>

<main>
  <p><i class="shadow" style="rotate: 90deg"></i></p>
  <p><i class="shadow" style="rotate: 215deg"></i></p>
  <p><i class="shadow" style="scale: -1 1"></i></p>
  <p><i class="shadow" style="scale: 1.8"></i></p>
  <p><i class="shadow" style="scale: 0.5"></i></p>
  <p style="rotate: 120deg"><i class="shadow"></i></p>

  <p><i class="blur" style="scale: 1.8"></i></p>
  <p><i class="blur" style="scale: 0.4"></i></p>
  <p style="scale: 1.4"><i class="blur" style="rotate: 30deg"></i></p>
  <p class="stripes"><b class="glass"></b></p>
  <p class="stripes"><b class="glass" style="scale: 1.6"></b></p>
  <p class="stripes"><b class="glass" style="scale: 0.4"></b></p>

  <p><i class="shadow masked" style="rotate: 90deg"></i></p>
  <p><i class="both" style="rotate: 160deg; scale: 1.4"></i></p>
  <p style="rotate: 90deg"><canvas {@attach paint((g) => {
    g.shadowColor = "#000c"; g.shadowOffsetY = 14; g.shadowBlur = 8; g.fillStyle = "#e84"; g.fillRect(20, 20, 60, 30);
  })}></canvas></p>
  <p style="scale: 1.5"><canvas {@attach paint((g) => {
    g.shadowColor = "#000c"; g.shadowOffsetX = 10; g.shadowBlur = 6; g.fillStyle = "#e84"; g.fillRect(20, 20, 40, 30);
  })}></canvas></p>
  <p><svg viewBox="0 0 100 100"><g transform="rotate(90 50 50)"><rect x="25" y="35" width="50" height="26" class="shadow" /></g></svg></p>
  <p style="rotate: -60deg"><svg viewBox="0 0 50 50"><rect x="12" y="18" width="25" height="13" class="shadow" /></svg></p>

  <p><i class="box" style="rotate: 90deg"></i></p>
  <p><i class="box" style="scale: 1.6"></i></p>
  <p><span style="rotate: 90deg">Ab</span></p>
  <p><span style="scale: 1.5">Ab</span></p>
  <p class="deep"><i class="shadow" style="transform: rotateY(40deg) rotate(90deg)"></i></p>
  <p style="rotate: 90deg"><input type="range" value="50"></p>
</main>

<style>
  :global(body) { background: #dde4ea; overflow: hidden; }
  main { display: grid; grid-template-columns: repeat(6, 190px); grid-auto-rows: 190px; }
  p { display: grid; place-items: center; margin: 0; }
  i { width: 60px; height: 30px; background: #2a7; }
  .shadow { filter: drop-shadow(0 16px 5px #000c); fill: #2a7; }
  .blur { filter: blur(5px); }
  .both { filter: blur(1px) drop-shadow(12px 6px 3px #a00); }
  .masked { mask: linear-gradient(90deg, #000 50%, transparent 50%); }
  .box { box-shadow: 0 16px 10px #000c; }
  .stripes { background: repeating-linear-gradient(90deg, #246 0 8px, #fff 8px 16px); }
  .glass { width: 90px; height: 90px; backdrop-filter: blur(4px); }
  .deep { perspective: 300px; }
  canvas { width: 100px; height: 100px; }
  svg { width: 100px; height: 100px; overflow: visible; }
  span { font: 700 40px "Segoe UI"; text-shadow: 0 14px 4px #000a; color: #2a7; }
  input { appearance: none; width: 120px; height: 8px; background: #89a; }
  input::-webkit-slider-thumb { appearance: none; width: 24px; height: 24px; background: #e84; filter: drop-shadow(0 12px 3px #000c); }
</style>
