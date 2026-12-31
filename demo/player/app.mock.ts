// Plays the app's part in previews, where the real one isn't running. Commands change `app`, the UI follows.
import type { App, Track } from "./app.host";

type Mutable<T> = { -readonly [K in keyof T]: T[K] };

export default function (app: Mutable<App>) {
  const current = () => app.tracks.find((t: Track) => t.id === app.currentId);
  const step = (by: number) => {
    const at = app.tracks.findIndex((t: Track) => t.id === app.currentId);
    app.currentId = app.tracks[(at + by + app.tracks.length) % app.tracks.length].id;
    app.positionSec = 0;
  };
  let last = 0;

  const commands = {
    play(id?: string) {
      if (id && id !== app.currentId) { app.currentId = id; app.positionSec = 0; }
      app.playing = true;
    },
    pause() { app.playing = false; },
    next() {
      if (!app.queue.length) return step(1);
      app.currentId = app.queue.shift()!;
      app.positionSec = 0;
    },
    previous() { if (app.positionSec > 3) app.positionSec = 0; else step(-1); },
    seek(sec: number) { app.positionSec = Math.max(0, Math.min(current()?.durationSec ?? 0, sec)); },
    setVolume(v: number) { app.volume = Math.max(0, Math.min(1, v)); },
    setShuffle(on: boolean) { app.shuffle = on; },
    cycleRepeat() { app.repeat = app.repeat === "off" ? "all" : app.repeat === "all" ? "one" : "off"; },
    toggleLike(id: string) { const track = app.tracks.find((t: Track) => t.id === id); if (track) track.liked = !track.liked; },
    enqueue(id: string) { app.queue.push(id); },
    removeFromQueue(index: number) { app.queue.splice(index, 1); },
    moveInQueue(from: number, to: number) { app.queue.splice(to, 0, ...app.queue.splice(from, 1)); },

    /** Called before every frame, with the time in seconds. */
    frame(_: App, t: number) {
      const passed = t - last;
      last = t;
      if (app.playing) app.positionSec += passed;
      if (app.positionSec >= (current()?.durationSec ?? Infinity)) commands.next();
      for (let i = 0; i < app.spectrum.length; i++) {
        const k = i / (app.spectrum.length - 1);
        const beat = Math.max(0, Math.sin(t * Math.PI * 2.06)) ** 6 * (1 - k) * 0.6;
        const target = app.playing ? Math.min(1, Math.abs(0.5 + 0.5 * Math.sin(t * (2.1 + i * 0.37) + i * 1.7)) * (0.75 - 0.5 * k) * 0.8 + beat + 0.06) : 0;
        app.spectrum[i] += (target - app.spectrum[i]) * (target > app.spectrum[i] ? 0.45 : 0.12);
      }
    },
  };
  return commands;
}
