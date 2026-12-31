<!-- Blurs and shadows of filters in something that cuts off its content: what the filter has made is cut, not what it's made
     from. For scenarios/cut.mjs, which compares cell by cell. -->
<script lang="ts">
  import { paint } from "ui";
  const shaded = (g: CanvasRenderingContext2D) => {
    g.beginPath(); g.arc(50, 50, 30, 0, 7); g.clip();
    g.shadowColor = "#000"; g.shadowOffsetX = 14; g.shadowOffsetY = 10; g.shadowBlur = 8; g.fillStyle = "#e84"; g.fillRect(20, 20, 40, 40);
  };
  const lit = (g: CanvasRenderingContext2D) => {
    g.fillStyle = "#246"; g.fillRect(10, 10, 80, 80);
    g.beginPath(); g.rect(20, 30, 50, 40); g.clip();
    g.globalCompositeOperation = "lighter"; g.fillStyle = "#e40"; g.fillRect(0, 40, 100, 20); g.beginPath(); g.arc(60, 50, 25, 0, 7); g.arc(40, 40, 18, 0, 7); g.fill();
  };
  const scrolled = (e: HTMLElement) => { e.scrollTop = 24; e.scrollLeft = 10; };
</script>

<main>
  <p><span class="round"><i class="shadow"></i></span></p>
  <p><span class="round"><i class="blur"></i></span></p>
  <p><span class="round" style="rotate: 30deg"><i class="shadow"></i></span></p>
  <p><span class="square"><i class="shadow"></i></span></p>
  <p><span class="square"><i class="blur"></i></span></p>
  <p><span class="round"><i class="hue"></i></span></p>

  <p><span class="circle"><i class="shadow"></i></span></p>
  <p><span class="polygon"><i class="blur"></i></span></p>
  <p><i class="shadow circle"></i></p>
  <p><i class="blur" style="clip-path: inset(6px 0 6px -20px round 14px)"></i></p>
  <p><i class="shadow masked"></i></p>
  <p><span class="round"><i class="shadow masked"></i></span></p>

  <p><span class="scroller" {@attach scrolled}><i class="shadow"></i><i class="shadow"></i><i class="shadow"></i></span></p>
  <p><span class="round"><b class="shadow"><i class="blur"></i></b></span></p>
  <p><span class="round"><b class="blur square"><i class="shadow"></i></b></span></p>
  <p><span class="round faded"><i class="shadow"></i><i class="shadow second"></i></span></p>
  <p><span class="round multiplied"><i class="shadow"></i></span></p>
  <p class="stripes"><span class="round"><b class="glass shadow"></b></span></p>

  <p class="deep"><span class="round"><i class="shadow" style="transform: rotateY(40deg)"></i></span></p>
  <p class="deep"><i class="shadow circle" style="transform: rotateY(40deg)"></i></p>
  <p class="deep"><i class="masked multiplied faded" style="transform: rotateY(40deg)"></i></p>
  <p class="deep"><span class="round" style="transform: rotateY(40deg)"><i class="shadow"></i></span></p>
  <p><span class="round">a <em class="shadow">bold</em></span></p>
  <p><span class="round"><input type="range" value="50"></span></p>

  <p><svg viewBox="0 0 100 100"><g clip-path="url(#hole)"><rect x="15" y="30" width="50" height="40" class="shadow" /></g>
    <defs><clipPath id="hole"><circle cx="50" cy="50" r="30" /></clipPath></defs></svg></p>
  <p><svg viewBox="0 0 100 100"><rect x="15" y="30" width="50" height="40" class="shadow" clip-path="url(#hole)" /></svg></p>
  <p><svg viewBox="0 0 100 100"><g clip-path="url(#hole)"><g opacity="0.6"><rect x="15" y="30" width="50" height="40" class="blur" /><circle cx="60" cy="50" r="20" class="shadow" /></g></g></svg></p>
  <p><span class="round"><svg viewBox="0 0 100 100"><rect x="15" y="10" width="70" height="60" class="shadow" /></svg></span></p>
  <p><canvas {@attach paint(shaded)}></canvas></p>
  <p><canvas {@attach paint(lit)}></canvas></p>

  <p><i class="shadow" style="margin-left: -170px"></i></p>
  <p><canvas {@attach paint(shaded)} style="border-radius: 40px; rotate: 20deg"></canvas></p>
  <p><span class="round"><canvas {@attach paint(shaded)}></canvas></span></p>
  <p><b class="faded"><i class="shadow"></i><i class="blur second"></i></b></p>
  <p><span class="round" style="scale: 1.5"><i class="blur"></i></span></p>
  <p><span class="square" style="rotate: 90deg"><i class="shadow"></i></span></p>

  <p><svg viewBox="0 0 100 100"><g mask="url(#half)"><rect x="30" y="30" width="40" height="40" class="blur" /></g>
    <defs><mask id="half" x="0" y="0" width="100" height="100" maskUnits="userSpaceOnUse"><rect width="50" height="100" fill="#fff" /><rect x="50" width="50" height="100" fill="#888" /></mask></defs></svg></p>
  <p><svg viewBox="0 0 100 100"><g opacity="0.6"><rect x="20" y="30" width="40" height="40" class="blur" /><circle cx="60" cy="50" r="20" class="shadow" /></g></svg></p>
  <p><svg viewBox="0 0 100 100"><rect x="10" y="10" width="80" height="80" fill="#fc8" /><g style="mix-blend-mode: multiply"><rect x="25" y="25" width="40" height="40" class="blur" /></g></svg></p>
  <p><i class="blur" style="margin-top: 98px"></i></p>
  <p><span class="round"><b class="shadow"><i class="shadow masked"></i></b></span></p>
  <p><span class="round"><i class="shadow" style="margin-left: -110px"></i></span></p>
</main>

<style>
  :global(body) { background: #dde4ea; overflow: hidden; }
  main { display: grid; grid-template-columns: repeat(6, 190px); grid-auto-rows: 114px; }
  p { display: grid; place-items: center; margin: 0; }
  i { display: block; width: 60px; height: 50px; background: #2a7; }
  b { display: grid; place-items: center; width: 80px; height: 60px; }
  em { font: 700 26px/40px "Segoe UI"; color: #a26; }
  span { display: grid; place-items: center; width: 90px; height: 60px; }
  .round { overflow: hidden; border-radius: 24px; background: #fff; }
  .square { overflow: hidden; background: #fff; }
  .shadow { filter: drop-shadow(12px 10px 4px #000); fill: #2a7; }
  .blur { filter: blur(5px); fill: #a26; }
  .hue { background: linear-gradient(90deg, #f43, #26d); filter: hue-rotate(80deg); width: 100px; height: 70px; }
  .circle { clip-path: circle(30px); }
  .polygon { clip-path: polygon(50% 0, 100% 60%, 70% 100%, 10% 80%); background: #fff; }
  .masked { mask: linear-gradient(90deg, #000 60%, transparent 90%); }
  .scroller { overflow: hidden; display: block; background: #fff; }
  .scroller i { margin: 10px 30px; width: 60px; height: 30px; }
  .faded { opacity: 0.6; }
  .second { margin-top: -30px; background: #a26; }
  .multiplied { mix-blend-mode: multiply; background: #fc8; }
  .stripes { background: repeating-linear-gradient(90deg, #246 0 8px, #fff 8px 16px); }
  .stripes .round { background: none; }
  .glass { backdrop-filter: blur(4px); background: #fd48; }
  .deep { perspective: 300px; }
  canvas { width: 100px; height: 100px; }
  svg { width: 100px; height: 100px; overflow: visible; }
  input { appearance: none; width: 70px; height: 8px; background: #89a; }
  input::-webkit-slider-thumb { appearance: none; width: 24px; height: 24px; background: #e84; filter: drop-shadow(0 22px 3px #000); }
</style>
