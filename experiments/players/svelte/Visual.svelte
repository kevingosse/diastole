<script lang="ts">
  import { app } from "host";
  import { paint } from "ui";

  /** The living part of the poster. mode: 0 arcs, 1 columns, 2 dots. */
  let { hue, mode }: { hue: number; mode: number } = $props();

  // draw() reads plain copies, never live values: paint() tracks what draw reads and restarts when it
  // changes, which sets t back to 0. During a colour tween t would stay at 0 and freeze all motion.
  let tint = 0;
  let want = 0;
  let live = false;
  let song: string | null = null;
  $effect(() => {
    tint = hue;
    want = mode;
    live = app.playing;
    song = app.currentId;
  });

  const TAU = Math.PI * 2;
  const level = new Float32Array(48);
  let last = -1;
  let phase = 0;
  let amp = 0;
  let born = -1; // when the shown composition started to open
  let leaving = -1; // when it started to close
  let shown = 0;
  let spin = 0;
  let seen: string | null = null;

  const lift = (h: number) => Math.max(0, Math.cos(((h - 100) * Math.PI) / 180));
  const ease = (x: number) => 1 - Math.pow(1 - Math.min(1, Math.max(0, x)), 3);

  function draw(g: CanvasRenderingContext2D, t: number, w: number, h: number) {
    const dt = last < 0 ? 0 : Math.min(0.25, Math.max(0, t - last));
    last = t;

    // Pausing lets the poster come to rest instead of freezing it.
    amp += ((live ? 1 : 0) - amp) * (1 - Math.exp(-dt * 4));
    let bass = 0;
    for (let i = 0; i < 48; i++) {
      const target = Math.min(1, app.spectrum[i] * (1 + i * 0.022)) * amp;
      level[i] += (target - level[i]) * (1 - Math.exp(-dt * (target > level[i] ? 26 : 7)));
      if (i < 5) bass += level[i] / 5;
    }

    // A new track kicks the rings round.
    if (seen !== song) {
      if (seen !== null) spin = 1;
      seen = song;
    }
    spin *= Math.exp(-dt * 2.6);
    phase += dt * (0.05 + amp * (0.12 + bass * 0.5) + spin * 4.2);

    if (born < 0) born = t + 0.1;
    if (shown !== want && leaving < 0) leaving = t;
    let open = Math.max(0, (t - born) * 1.15);
    if (leaving >= 0) {
      const gone = (t - leaving) / 0.24;
      open = Math.min(open, 1 - gone);
      if (gone >= 1) {
        shown = want;
        leaving = -1;
        born = t;
        open = 0;
      }
    }

    const ink = `oklch(0.2 0.045 ${tint})`;
    const paper = `oklch(0.975 0.015 ${tint})`;
    const signal = `oklch(${0.72 + 0.15 * lift(tint + 140)} 0.17 ${tint + 140})`;
    g.clearRect(0, 0, w, h);

    if (shown === 0) {
      const cx = w * 0.4;
      const cy = h * 0.56;
      const size = Math.max(w * 0.98, h * 1.1);
      for (let i = 0; i < 8; i++) {
        const grow = ease(open * 1.5 - i * 0.09);
        const r = size * 0.092 * Math.pow(1.36, i);
        const thick = r * 0.36 * 0.8;
        const mid = r + thick / 2;
        const turn = (i % 2 ? -1 : 1) * phase * (2.1 / (1 + i * 0.5)) + i * 0.83;

        g.globalAlpha = 0.26 * grow;
        g.strokeStyle = ink;
        g.lineWidth = 1;
        g.beginPath();
        g.arc(cx, cy, mid, 0, TAU);
        g.stroke();
        g.globalAlpha = 1;

        for (let j = 0; j < 6; j++) {
          const v = level[(7 - i) * 6 + j];
          const sweep = (0.07 + 0.9 * Math.pow(v, 0.8)) * (TAU / 6) * grow;
          const a = turn + (j * TAU) / 6;
          const pick = (i * 5 + j * 3) % 11;
          g.strokeStyle = pick === 1 || pick === 7 ? paper : pick === 4 ? signal : ink;
          g.lineWidth = thick * (0.3 + 0.7 * Math.min(1, v * 1.25));
          g.beginPath();
          g.arc(cx, cy, mid, a - sweep / 2, a + sweep / 2);
          g.stroke();
        }
      }
      g.fillStyle = signal;
      g.beginPath();
      g.arc(cx, cy, size * (0.036 + 0.034 * bass) * ease(open * 2), 0, TAU);
      g.fill();
    } else if (shown === 1) {
      const step = w / 48;
      for (let i = 0; i < 48; i++) {
        const grow = ease(open * 1.8 - i * 0.012);
        const v = level[i];
        const tall = h * (0.05 + 0.9 * v) * grow;
        const wide = step * (0.16 + 0.84 * v);
        g.fillStyle = i % 9 === 4 ? paper : i % 13 === 6 ? signal : ink;
        g.fillRect(step * (i + 0.5) - wide / 2, h - tall, wide, tall);
      }
    } else {
      const cols = Math.max(14, Math.round(w / 26));
      const cell = w / cols;
      const rows = Math.ceil(h / cell);
      for (let x = 0; x < cols; x++) {
        const v = level[Math.min(47, Math.floor((x / cols) * 48))];
        for (let y = 0; y < rows; y++) {
          const up = (rows - y - 0.5) / rows;
          const fill = Math.min(1, Math.max(0.09, (v * 1.25 - up) * 1.7 + 0.42 * (1 - up)));
          g.fillStyle = (x * 7 + y * 5) % 23 === 3 ? signal : (x * 3 + y * 11) % 17 === 5 ? paper : ink;
          g.beginPath();
          g.arc(cell * (x + 0.5), h - cell * (rows - y - 0.5), cell * 0.5 * fill * ease(open * 1.6 - up * 0.5), 0, TAU);
          g.fill();
        }
      }
    }
  }
</script>

<canvas {@attach paint(draw)}></canvas>

<style>
  canvas { display: block; width: 100%; height: 100%; }
</style>
