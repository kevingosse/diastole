// Selecting text in fields, with the mouse and with keys: the engine must do what a browser does. Clicks, two and three of them, clicks
// with Shift, drags and all keys that move the caret, at random places in fields of many kinds. After each step, the same must be
// selected, and the field must have scrolled as far.
import { App, sleep } from '../lib/app.mjs';

export const only = ['engine'];

/** Numbers that look random, but are the same every time. */
function random(seed) {
  return below => {
    seed = (seed + 0x6d2b79f5) | 0;
    let t = Math.imul(seed ^ (seed >>> 15), 1 | seed);
    t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t;
    return ((t ^ (t >>> 14)) >>> 0) % below;
  };
}

const events = { double: 2, triple: 3 };

// Two clicks on an emoji also select the character before it in Chromium. The engine doesn't copy that.
const withEmoji = new Set([4, 11]);
// These have more text than room. Near their edges they scroll while the button is down, and how far depends on the time.
const scrolling = new Set([1, 2, 4, 7, 14]);
const keys = ['Left', 'Right', 'Up', 'Down', 'Home', 'End', 'PageUp', 'PageDown'];

const numbers = entry => entry.match(/\d+/g).map(Number);

/** Keys that go nowhere in the browser, although the engine does something. Ctrl and Left never leave a line in Chromium: the engine
 *  goes on to the line before, like other programs. And page keys at the end of the text only scroll, with an animation. */
function stays(key, before, now) {
  const [from, to] = numbers(before), [start, end] = numbers(now);
  if (/ctrl.*Left/.test(key)) return start === end ? start === from || start === to : start === from && end === to;
  return /Page/.test(key) && start === from && end === to;
}

/** What to do in the fields, which are at these places. */
function plan(places) {
  const roll = random(+(process.env.SEED ?? 1)), count = +(process.env.COUNT ?? 160);
  const bottom = Math.max(...places.map(([, y, , h]) => y + h)) + 8;
  // Never twice in a row into the same field: two clicks at nearly the same place are a double click.
  const steps = [];
  for (let i = 0, field = 0; i < count; i++) {
    field = (field + 1 + roll(places.length - 1)) % places.length;
    const [x, y, w, h] = places[field], add = (...poke) => steps.push({ field, poke });
    const edge = scrolling.has(field) ? 14 : 3, top = Math.min(edge, h / 2 - 3);
    const point = () => [Math.round(x + edge + roll(w - 2 * edge - (scrolling.has(field) ? 16 : 0))), Math.round(y + top + roll(h - 2 * top))];
    const outside = () => [Math.max(2, Math.round(x - 40 + roll(w + 80))), Math.min(bottom, Math.max(2, Math.round(y - 30 + roll(h + 60))))];
    const how = withEmoji.has(field) ? ['click', 'drag'][roll(2)] : ['click', 'click', 'double', 'triple', 'drag', 'drag'][roll(6)];
    const first = point();
    add(how, ...first, ...how !== 'drag' ? [] : roll(3) === 0 && !scrolling.has(field) ? outside() : point());
    const next = point();
    if (roll(4) === 0 && Math.hypot(next[0] - first[0], next[1] - first[1]) > 12) add('extend', ...next);
    for (let more = roll(4); more > 0; more--) add('press', ['', '', 'shift+', 'ctrl+', 'ctrl+shift+'][roll(5)] + keys[roll(keys.length)]);
  }
  return steps;
}

/** Does all of it in both, and returns what's selected in other ways: the number of the step, and a line about it. */
async function compare(t, name) {
  const apps = await Promise.all(['web', 'engine'].map(async backend => {
    const app = new App(t.bin, '--data', t.path(`data-${name}-${backend}`), '--backend', backend, '--ui', t.package('clicks'), '--paused');
    t.cleanup(() => app.kill());
    await app.ready();
    await app.poke('click', 1150, 750);  // on nothing, only to wake the browser up
    await sleep(200);
    return app;
  }));
  const both = what => Promise.all(apps.map(what)), [places, others] = (await both(app => app.state())).map(s => s.places);
  t.check(places.every((p, i) => p.every((v, k) => Math.abs(v - others[i][k]) < 1.1)), `the fields are where they are in a browser: ${JSON.stringify(places)}, ${JSON.stringify(others)}`);
  const steps = plan(places);
  for (const { poke } of steps) await both(app => app.poke(...poke));
  await both(app => app.settle());
  const wanted = steps.reduce((sum, { poke }) => sum + (events[poke[0]] ?? 1), 0);
  let logs;
  for (const end = performance.now() + 8000; ;) {
    logs = (await both(app => app.state())).map(s => s.log);
    if (logs.every(l => l.length >= wanted) || performance.now() > end) break;
    await sleep(50);
  }
  await both(app => app.kill());
  t.equal(logs.map(l => l.length), [wanted, wanted], 'what arrived');

  // After a difference, the rest of what happens in that field may differ, too.
  const wrong = new Map(), spoilt = new Set(), apart = new Set();
  let at = 0;
  for (const [i, { field, poke }] of steps.entries()) {
    const n = events[poke[0]] ?? 1, [web, engine] = logs.map(l => l.slice(at, at + n)), before = logs[0][at - 1] ?? 'nothing';
    at += n;
    if (poke[0] !== 'press' && poke[0] !== 'extend') spoilt.delete(field);
    if (web.join() === engine.join()) { apart.delete(field); continue; }
    if (poke[0] === 'press' && (stays(poke[1], before, web[0]) || oneLetter(steps[i - 1].poke, before))) apart.add(field);
    if (spoilt.has(field) || apart.has(field)) continue;
    spoilt.add(field);
    wrong.set(i, `step ${i}, field ${field}, ${poke.join(' ')}, from ${before}: ${engine.join(' | ')}, should be ${web.join(' | ')}`);
  }
  return [wrong, steps.length];
}

/** Shift and a click on a single character that two clicks have selected: Chromium's caret is in front of it then, not behind it. */
function oneLetter(poke, before) {
  const [from, to] = numbers(before);
  return poke[0] === 'extend' && to === from + 1;
}

export default async function (t) {
  let [wrong, count] = await compare(t, 'one');
  // A user who types at the same time can disturb the browser, which asks the real keyboard for Shift. Not twice at the same step.
  if (wrong.size) {
    const [again] = await compare(t, 'two');
    wrong = new Map([...wrong].filter(([step]) => again.has(step)));
  }
  const lines = [...wrong.values()];
  if (process.env.ALL) for (const line of lines) t.note(line);
  t.check(lines.length === 0, `${lines.length} of ${count} steps select something else, for example ${lines.slice(0, 3).join('; ')}`);
  t.note(`${count} steps`);
}
