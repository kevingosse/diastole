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

  /** @param {{ bytes: Buffer, readable: Function }} built @param {{ data, streams, state, size, scale, mock }} options */
  async open(built, { data, streams, state = null, size, scale = 1, mock }) {
    this.built = built;
    const file = path.join(this.#folder, "ui.dia");
    fs.writeFileSync(file, built.bytes);
    const init = [mock && (await bundleMock(mock)), fs.readFileSync(INIT, "utf8")].filter(Boolean).join("\n");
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

  advance(ms, quick = false) {
    return this.page(`advance(${ms}, ${quick})`);
  }

  /** Runs "click .play; type .search blue; wait 300". Anything that doesn't land where it was meant to is a PROBLEM. */
  async act(script) {
    for (const [verb, target, rest] of parseActions(script)) await this.#one(verb, target, rest);
  }

  async #one(verb, target, rest) {
    switch (verb) {
      case "wait": return void (await this.advance(Number(target) || 0));
      case "set": {
        const error = await this.page(`set(${JSON.stringify(target)}, ${JSON.stringify(readValue(rest))})`);
        if (error) throw new ActionError(error);
        return void (await this.advance(0));
      }
      case "key": return this.#key(target);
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
        await this.#key("Control+a");
        await this.#driver.request("text", { text: rest });
        const now = await this.page("focused()");
        if (!now.value?.includes(rest)) this.notes.push(`PROBLEM: typed "${rest}", but the focus is on ${now.what}`);
      }
    } else if (verb === "drag") {
      const end = await this.#dragEnd(spot, rest);
      await mouse("down", spot.x, spot.y);
      for (let i = 1; i <= 8; i++) {
        await mouse("move", spot.x + ((end.x - spot.x) * i) / 8, spot.y + ((end.y - spot.y) * i) / 8);
        await this.advance(16);
      }
      await mouse("up", end.x, end.y);
    } else if (verb === "scroll") {
      const amount = Number(rest) || 0;
      await mouse("wheel", spot.x, spot.y, { dy: amount });
      await this.advance(200);
    }
    await this.advance(0);
  }

  async #locate(target, verb) {
    const spot = await this.page(`locate(${JSON.stringify(target)})`);
    if (spot.error) throw new ActionError(`${verb}: ${spot.error}${spot.hint ? `\n    ${spot.hint}` : ""}`);
    const many = spot.count > 1 ? `, the first of ${spot.count}` : "";
    if (spot.reached) this.notes.push(`${verb} ${spot.what}${many} at ${Math.round(spot.x)}, ${Math.round(spot.y)}`);
    else this.notes.push(`PROBLEM: ${verb} ${target} lands on ${spot.hit}, which covers ${spot.what}${many}`);
    return spot;
  }

  /** "drag .seek 0.7" goes to 70 % of its width, "drag .a .b" to another element, "drag .a 40,-10" by an offset. */
  async #dragEnd(from, rest) {
    const [x, y, w, h] = from.box;
    if (/^-?[\d.]+\s*,\s*-?[\d.]+$/.test(rest)) { const [dx, dy] = rest.split(",").map(Number); return { x: from.x + dx, y: from.y + dy }; }
    if (/^[\d.]+$/.test(rest)) return w >= h ? { x: x + w * Number(rest), y: from.y } : { x: from.x, y: y + h * (1 - Number(rest)) };
    const to = await this.page(`locate(${JSON.stringify(rest.replace(/^to\s+/, ""))})`);
    if (to.error) throw new ActionError(`drag: ${to.error}`);
    return to;
  }

  async #key(chord) {
    const parts = chord.split("+"), key = parts.pop() || "+", mods = parts.map((m) => m.toLowerCase());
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
    if (calls.length) this.notes.push(`the UI called ${list(calls.map(({ m, a }) => `${m}(${a.map((v) => JSON.stringify(v)).join(", ")})`))}`);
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

/** `click ".list .row"; type .search deep blue` becomes [["click", ".list .row", ""], ["type", ".search", "deep blue"]]. */
export function parseActions(script) {
  const steps = script.match(/(?:"[^"]*"|'[^']*'|[^;"'])+/g) ?? [];
  return steps.map((s) => s.trim()).filter(Boolean).map((step) => {
    const [, verb, double, single, plain, rest] = /^(\w+)\s*(?:(?:"([^"]*)"|'([^']*)')(?=\s|$)|(\S+))?\s*([\s\S]*)$/.exec(step) ?? [];
    if (!VERBS.has(verb)) throw new ActionError(`'${step}' is not an action. Available: ${[...VERBS].join(", ")}`);
    let target = plain;
    const quote = double ?? single;
    // "Text in quotes" means the element that shows this text. Quotes around a selector only allow spaces in it.
    if (quote !== undefined) target = /^[.#[:*]|^[a-z]+[.#[:\s>]/.test(quote) ? quote : `"${quote}"`;
    if (target === undefined) throw new ActionError(`'${step}' needs a target`);
    return [verb, target, rest.replace(/^(["'])([\s\S]*)\1$/, "$2")];
  });
}
const VERBS = new Set(["click", "dblclick", "rightclick", "hover", "type", "key", "drag", "scroll", "wait", "set"]);

function readValue(text) {
  try { return JSON.parse(text); } catch { return text; }
}

const list = (items) => (items.length > 6 ? `${items.slice(0, 5).join(", ")} and ${items.length - 5} more` : items.join(", "));

async function bundleMock(source) {
  const { code } = await esbuild.transform(source, { loader: "ts", format: "iife", globalName: "__mock", target: "es2022" });
  return code;
}
