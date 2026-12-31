<!-- Canvases that may rest and some that may not, for scenarios/resting-canvases.mjs. -->
<script lang="ts">
  import { paint } from "ui";
  type Draw = (g: CanvasRenderingContext2D, t: number, w: number, h: number) => void;

  const draws: Record<string, number> = {};
  let counted = $state<Record<string, number>>({}), waits = $state<Record<string, number>>({});
  const drawn: number[] = [];
  let times = $state.raw<number[]>([]);  // when "shapes" was drawn
  let hue = $state(0);
  let plain = 0;  // nobody is told when it changes
  let clicked = 0, waiting = "", level = 100, last = 0;

  const counting = (name: string, draw: Draw): Draw => (g, t, w, h) => { draws[name] = (draws[name] ?? 0) + 1; if (name === "shapes") drawn.push(Math.round(performance.now())); draw(g, t, w, h); };
  const fill: Draw = (g, _, w, h) => {
    g.fillStyle = `hsl(${hue + plain} 80% 50%)`;
    g.fillRect(0, 0, w, h);
    if (!waiting) return;
    const name = waiting, ms = Math.round(performance.now() - clicked);
    waiting = "";
    queueMicrotask(() => { waits = { ...waits, [name]: ms }; });
  };
  const settle: Draw = (g, t, w, h) => {
    level += (0 - level) * (1 - Math.exp(-(t - last) * 12));
    last = t;
    g.fillStyle = "white";
    g.fillRect(0, h - 5 - level / 2, w, 5);
  };
  const shapes: Draw = (g, _, w, h) => {
    const light = g.createLinearGradient(0, 0, w, 0), leaf = new Path2D();
    light.addColorStop(0, "#40c080");
    light.addColorStop(1, "#2060c0");
    leaf.arc(w / 2, h / 2, 25, 0, 5);
    leaf.closePath();
    g.fillStyle = light;
    g.fill(leaf);
  };
  const text: Draw = (g, _, w) => {
    g.save();
    g.font = "bold 24px system-ui";
    const { width } = g.measureText("Wait");
    g.restore();
    g.globalAlpha *= 0.5;
    g.fillStyle = "white";
    g.fillText("Wait", w - width, 30);
  };
  const dice: Draw = (g, _, w, h) => { g.fillStyle = Math.random() < 2 ? "gray" : "white"; g.fillRect(0, 0, w, h); };

  const change = (name: string, run: () => void) => () => { clicked = performance.now(); waiting = name; run(); };
</script>

<button onclick={() => { counted = { ...draws }; times = [...drawn]; }}>count</button>
<button onclick={change("reactive", () => (hue += 90))}>reactive</button>
<button onclick={change("plain", () => (plain += 90))}>plain</button>
<canvas {@attach paint(counting("fill", fill))}></canvas>
<canvas {@attach paint(counting("settle", settle))}></canvas>
<canvas {@attach paint(counting("shapes", shapes))}></canvas>
<canvas {@attach paint(counting("text", text))}></canvas>
<canvas {@attach paint(counting("dice", dice))}></canvas>
<canvas {@attach paint(counting("always", shapes), () => true)}></canvas>

<style>
  :global(body) { background: #101018; color: white; }
  button { display: block; width: 100px; height: 30px; }
  canvas { display: block; width: 100px; height: 60px; }
</style>
