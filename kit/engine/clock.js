// Time, timers and frames. The host calls `runTimers` when the next one is due, and `runFrame` before a picture when
// somebody asked for it.
const native = globalThis.__dia;
const timers = new Map();
let ids = 0, frames = new Map(), frameTime = null;

/** Milliseconds since the UI started. Stands still during a frame, so that everything in it agrees. */
export const now = () => frameTime ?? native.now();

function later(run, ms, every, args) {
  const id = ++ids;
  timers.set(id, { at: native.now() + Math.max(0, Number(ms) || 0), every, run: args.length ? () => run(...args) : run });
  native.wake(nextTimer());
  return id;
}
const nextTimer = () => { let next = Infinity; for (const { at } of timers.values()) if (at < next) next = at; return next; };

export function runTimers(time) {
  for (const [id, timer] of [...timers].filter(([, t]) => t.at <= time).sort((a, b) => a[1].at - b[1].at)) {
    if (!timers.has(id)) continue; // cleared by an earlier one
    if (timer.every) timer.at = Math.max(timer.at + timer.every, time); else timers.delete(id);
    guarded(timer.run);
  }
  native.wake(nextTimer());
}

/** Runs what asked for this frame. */
export function runFrame(time) {
  frameTime = time;
  const current = frames;
  frames = new Map();
  for (const run of current.values()) guarded(() => run(time));
  frameTime = null;
}

export function guarded(run) {
  try { return run(); } catch (error) { console.error(error); }
}

globalThis.performance = { now };
globalThis.setTimeout = (run, ms, ...args) => later(run, ms, 0, args);
globalThis.setInterval = (run, ms, ...args) => later(run, ms, Math.max(4, Number(ms) || 0), args);
globalThis.clearTimeout = globalThis.clearInterval = (id) => { timers.delete(id); };
globalThis.requestAnimationFrame = (run) => { frames.set(++ids, run); native.requestFrame(); return ids; };
globalThis.cancelAnimationFrame = (id) => { frames.delete(id); };
