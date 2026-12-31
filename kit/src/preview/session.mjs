// One previewed UI: does things to it, moves its clock, takes pictures.
import fs from "node:fs";
import os from "node:os";
import path from "node:path";
import esbuild from "esbuild";
import { Driver } from "./driver.mjs";
import { contactSheet, decode, encode } from "./png.mjs";

const INIT = path.resolve(import.meta.dirname, "../../web/preview.js");
export class ActionError extends Error {}

export class Session {
  /** What the commands reported, in order, as lines for the agent. */
  notes = [];
  #driver = new Driver();
  #folder = fs.mkdtempSync(path.join(os.tmpdir(), "diastole-"));
  #held = null; // where `hold` left the mouse, with the button down

  /** @param {{ bytes: Buffer, readable: Function }} built @param {{ data, streams, state, size, scale, mock, look }} options `look`: settings of the user to pretend, { "prefers-color-scheme": "dark" } */
  async open(built, { data, streams, state = null, size, scale = 1, mock, look = {} }) {
    this.built = built;
    const file = path.join(this.#folder, "ui.dia");
    fs.writeFileSync(file, built.bytes);
    const init = [`globalThis.__look = ${JSON.stringify(look)};`, mock && (await bundleMock(mock)), fs.readFileSync(INIT, "utf8")].filter(Boolean).join("\n");
    try {
      const { marks, log } = await this.#driver.request("open", { package: file, size, scale, data, streams, state, init });
      this.#report(log);
      if (!marks) this.notes.push("PROBLEM: the UI starts, but shows nothing at all");
    } catch (error) {
      this.#report(error.log);
      throw error;
    }
  }

  async page(call) {
    const { value } = await this.#driver.request("eval", { js: `__preview.${call}` });
    return value;
  }

  /** For tests: any expression, in the page. */
  async evaluate(js) {
    return (await this.#driver.request("eval", { js })).value;
  }

  /** Moves the clock, in portions: an answer that takes long means that the UI is stuck. */
  async advance(ms, quick = false) {
    const part = Math.min(ms, 3000), now = await this.page(`advance(${part}, ${quick})`);
    return ms > part ? this.advance(ms - part, quick) : now;
  }

  /** Runs "click .play; type .search blue; wait 300". Anything that doesn't land where it was meant to is a PROBLEM. */
  async act(script) {
    for (const [verb, target, rest] of parseActions(script)) await this.#one(verb, target, rest);
  }

  /** The same, and then lets the UI come to rest. A `wait` at the end says which moment is wanted instead. */
  async actAndRest(script) {
    await this.act(script);
    const last = parseActions(script).at(-1);
    if (last && last[0] !== "wait") await this.page("rest(1000)");
  }

  async #one(verb, target, rest) {
    switch (verb) {
      case "wait": {
        // Only the end of a long wait is worth every frame.
        const ms = Number(target) || 0, end = Math.min(ms, 1000);
        if (ms > end) await this.advance(ms - end, true);
        return void (await this.advance(end));
      }
      case "set": {
        const error = await this.page(`set(${JSON.stringify(target)}, ${JSON.stringify(readValue(rest))})`);
        if (error) throw new ActionError(error);
        return void (await this.advance(0));
      }
      case "key": return this.#key(target);
      case "drop": {
        if (!this.#held) throw new ActionError("drop: nothing is held. First: hold .a .b");
        const { x, y } = this.#held;
        this.#held = null;
        await this.#driver.request("mouse", { type: "up", x, y, button: "left" });
        return void (await this.advance(0));
      }
    }
    const spot = await this.#locate(target, verb);
    const mouse = (type, x, y, more) => this.#driver.request("mouse", { type, x, y, button: "left", ...more });
    await mouse("move", spot.x, spot.y);
    await this.advance(0);
    if (verb === "click" || verb === "dblclick" || verb === "rightclick" || verb === "type") {
      const button = verb === "rightclick" ? "right" : "left";
      for (let clicks = 1; clicks <= (verb === "dblclick" ? 2 : 1); clicks++) {
        await mouse("down", spot.x, spot.y, { button, clicks });
        await this.advance(16);
        await mouse("up", spot.x, spot.y, { button, clicks });
        await this.advance(0);
      }
      if (verb === "type") {
        await this.#key(process.platform === "darwin" ? "Meta+a" : "Control+a");
        await this.#driver.request("text", { text: rest });
        const now = await this.page("focused()");
        if (!now.value?.includes(rest)) this.notes.push(`PROBLEM: typed "${rest}", but the focus is on ${now.what}`);
      }
    } else if (verb === "drag" || verb === "hold") {
      const end = await this.#dragEnd(spot, rest);
      await mouse("down", spot.x, spot.y);
      for (let i = 1; i <= 8; i++) {
        await mouse("move", spot.x + ((end.x - spot.x) * i) / 8, spot.y + ((end.y - spot.y) * i) / 8);
        await this.advance(16);
      }
      if (verb === "hold") this.#held = end;
      else await mouse("up", end.x, end.y);
    } else if (verb === "scroll") {
      const amount = Number(rest) || 0;
      await mouse("wheel", spot.x, spot.y, { dy: amount });
      await this.advance(200);
    }
    await this.advance(0);
  }

  async #locate(target, verb) {
    const look = () => this.page(`locate(${JSON.stringify(target)})`);
    let spot = await look(), waited = 0;
    if (spot.error) throw new ActionError(`${verb}: ${spot.error}${spot.hint ? `\n    ${spot.hint}` : ""}`);
    // Like a person: what has just been opened has to stand still before it can be hit.
    while (spot.moving && waited < 1000) {
      const { x, y } = spot;
      await this.advance(50);
      const next = await look();
      if (next.error) break;
      spot = next;
      if (Math.hypot(spot.x - x, spot.y - y) < 0.5) break;
      waited += 50;
    }
    const many = spot.count > 1 ? `, the first of ${spot.count}` : "";
    if (spot.why) this.notes.push(`PROBLEM: ${verb} ${target} ${spot.why}${many && `. That's${many.slice(1)} that match`}`);
    else this.notes.push(`${verb} ${spot.what}${many} at ${Math.round(spot.x)}, ${Math.round(spot.y)}${waited ? `, after ${waited} ms, when it stood still` : ""}`);
    return spot;
  }

  /** "drag .seek 0.7" goes to 70 % of its width, "drag .a .b" to another element, "drag .a 40,-10" by an offset. `hold` is the same without letting go. */
  async #dragEnd(from, rest) {
    const [x, y, w, h] = from.box;
    if (/^-?[\d.]+\s*,\s*-?[\d.]+$/.test(rest)) { const [dx, dy] = rest.split(",").map(Number); return { x: from.x + dx, y: from.y + dy }; }
    if (/^[\d.]+$/.test(rest)) return w >= h ? { x: x + w * Number(rest), y: from.y } : { x: from.x, y: y + h * (1 - Number(rest)) };
    const to = await this.page(`locate(${JSON.stringify(rest.replace(/^to\s+/, ""))})`);
    if (to.error) throw new ActionError(`drag: ${to.error}`);
    return to;
  }

  async #key(chord) {
    const { key, mods } = readKey(chord);
    await this.#driver.request("key", { type: "down", key, mods });
    await this.advance(16);
    await this.#driver.request("key", { type: "up", key, mods });
    await this.advance(0);
  }

  /** One picture per time, in ms from now. Several make one sheet. @returns {Promise<Buffer>} a PNG */
  async shoot(times, clip) {
    let box;
    if (clip) {
      const spot = await this.page(`locate(${JSON.stringify(clip)})`);
      if (spot.error) throw new ActionError(`clip: ${spot.error}`);
      box = spot.box;
    }
    const frames = [], file = path.join(this.#folder, "frame.png");
    let now = 0;
    for (const time of times) {
      await this.advance(Math.max(0, time - now));
      now = Math.max(now, time);
      await this.#driver.request("capture", { path: file, clip: box });
      frames.push(fs.readFileSync(file));
    }
    return frames.length === 1 ? frames[0] : encode(contactSheet(frames.map(decode), times.map((time) => `${time} ms`)));
  }

  /** What happened since the last call: commands the UI called, its log, slow drawing. */
  async collect() {
    const { calls } = await this.#driver.request("calls");
    if (calls.length) this.notes.push(`the UI called ${listCalls(calls)}`);
    this.#report((await this.#driver.request("log")).log);
    const cost = await this.page("cost()");
    if (cost.worst > 6) this.notes.push(`SLOW: canvas drawing and scripts take ${cost.typical} ms per frame, ${cost.worst} ms at worst. A frame has 16 ms for everything`);
    return this.notes.splice(0);
  }

  #report(log = []) {
    const seen = new Map();
    for (const { l, m } of log) {
      const text = `${l === "info" ? "log" : l}: ${this.built.readable(m)}`;
      seen.set(text, (seen.get(text) ?? 0) + 1);
    }
    for (const [text, times] of seen) this.notes.push(times > 1 ? `${text} (${times} times)` : text);
  }

  close() {
    this.#driver.close();
    fs.rmSync(this.#folder, { recursive: true, force: true, maxRetries: 5, retryDelay: 50 });
  }
}

/**
 * `click .list .row; type "Search" deep blue` becomes [["click", ".list .row", ""], ["type", '"Search"', "deep blue"]].
 * Quotes stay around a target: only the page knows whether they hold a text or a selector.
 */
export function parseActions(script) {
  const steps = script.match(/(?:"[^"]*"|'[^']*'|[^;"'])+/g) ?? [];
  return steps.map((s) => s.trim()).filter(Boolean).map((step) => {
    const [, verb, double, single, plain, rest] = /^(\w+)\s*(?:(?:"([^"]*)"|'([^']*)')(?=\s|$)|(\S+))?\s*([\s\S]*)$/.exec(step) ?? [];
    if (!VERBS.has(verb)) throw new ActionError(`'${step}' is not an action. Available: ${[...VERBS].join(", ")}`);
    const quote = double ?? single;
    if (verb === "drop") {
      if (step !== "drop") throw new ActionError(`'${step}': drop lets go where "hold" ended, nothing can follow it`);
      return [verb, "", ""];
    }
    if (quote === undefined && plain === undefined) throw new ActionError(`'${step}' needs a target`);
    if (verb === "wait") {
      const [, ms] = /^wait\s+(\d+)\s*(?:ms)?$/.exec(step) ?? [];
      if (!ms) throw new ActionError(`'${step}': say how many milliseconds, like "wait 300"`);
      return [verb, ms, ""];
    }
    if (POINTS.has(verb) || verb === "key") {
      if (quote !== undefined && rest) throw new ActionError(`'${step}': nothing can follow the target`);
      if (verb === "key") return [verb, quote ?? `${plain} ${rest}`.trim(), ""];
      return [verb, quote === undefined ? `${plain} ${rest}`.trim() : `"${quote}"`, ""];
    }
    if (verb === "scroll" && quote === undefined) {
      const [, target, amount] = /^(.*\S)\s+(\S+)$/s.exec(`${plain} ${rest}`) ?? [];
      if (target) return [verb, target, amount];
    }
    const target = quote === undefined ? plain : TAKES_QUOTES.has(verb) ? `"${quote}"` : quote;
    return [verb, target, verb === "drag" || verb === "hold" ? rest : rest.replace(/^(["'])([\s\S]*)\1$/, "$2")];
  });
}
const POINTS = new Set(["click", "dblclick", "rightclick", "hover"]), TAKES_QUOTES = new Set(["type", "drag", "hold", "scroll"]);
const VERBS = new Set([...POINTS, "type", "key", "drag", "hold", "drop", "scroll", "wait", "set"]);

const KEYS = ["Enter", "Tab", "Escape", "Backspace", "Delete", "ArrowLeft", "ArrowRight", "ArrowUp", "ArrowDown", "Home", "End", "PageUp", "PageDown", "Insert", "CapsLock", "ContextMenu", "Shift", "Control", "Alt", "Meta",
  ...Array.from({ length: 24 }, (_, i) => `F${i + 1}`)];
const OTHER_NAMES = { space: " ", spacebar: " ", esc: "Escape", return: "Enter", del: "Delete", ins: "Insert", left: "ArrowLeft", right: "ArrowRight", up: "ArrowUp", down: "ArrowDown", ctrl: "Control", cmd: "Meta", win: "Meta" };
const MODIFIERS = ["ctrl", "control", "shift", "alt", "meta", "cmd", "win"];

/** "a", "Escape", "Space" or "Ctrl+F": the DOM's name of the key, and what's held with it. */
export function readKey(chord) {
  const parts = chord.split("+").map((part) => part.trim() || part), name = parts.pop() || "+", mods = parts.filter(Boolean).map((m) => m.toLowerCase());
  const strange = mods.find((m) => !MODIFIERS.includes(m)), small = name.toLowerCase();
  if (strange) throw new ActionError(`key ${chord}: "${strange}" can't be held. Only Ctrl, Shift, Alt and Meta can`);
  const key = [...name].length === 1 ? name : OTHER_NAMES[small] ?? KEYS.find((k) => k.toLowerCase() === small);
  if (!key) throw new ActionError(`key ${chord}: no key is called "${name}". It's one character, Space, ${KEYS.slice(0, 13).join(", ")}, or F1 to F24. To write a text: type .field some text`);
  return { key, mods };
}

function readValue(text) {
  try { return JSON.parse(text); } catch { return text; }
}

/** add("a"), add("b"), seek(1) … seek(9) (12 times): only calls of the same command in a row are left out. */
export function listCalls(calls) {
  const rows = [];
  for (const { m, a } of calls) {
    const text = `${m}(${a.map((v) => JSON.stringify(v)).join(", ")})`;
    if (rows.at(-1)?.m === m) rows.at(-1).texts.push(text); else rows.push({ m, texts: [text] });
  }
  const told = rows.slice(0, 12).map(({ texts }) => (texts.length > 3 ? `${texts[0]} … ${texts.at(-1)} (${texts.length} times)` : texts.join(", "))), rest = rows.slice(12);
  return told.join(", ") + (rest.length ? `, and then ${rest.flatMap((r) => r.texts).length} more calls of ${[...new Set(rest.map((r) => r.m))].join(", ")}` : "");
}

async function bundleMock(source) {
  const { code } = await esbuild.transform(source, { loader: "ts", format: "iife", globalName: "__mock", target: "es2022" });
  return code;
}
