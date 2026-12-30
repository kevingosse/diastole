// Talks to diastole-preview, the program that shows a package off screen. The protocol is in docs/architecture.md.
import { spawn } from "node:child_process";
import fs from "node:fs";
import path from "node:path";
import readline from "node:readline";

/** DIASTOLE_PREVIEW replaces the program: a path, or a JSON array with the program and its arguments. */
function findProgram() {
  const other = process.env.DIASTOLE_PREVIEW;
  if (other) return other.startsWith("[") ? JSON.parse(other) : [other];
  const kit = path.resolve(import.meta.dirname, "../.."), name = process.platform === "win32" ? "diastole-preview.exe" : "diastole-preview";
  const found = [path.join(kit, "bin", name), path.join(kit, "../build/bin", name)].find((file) => fs.existsSync(file));
  if (!found) throw new Error(`the preview program ${name} is missing from the kit`);
  return [found];
}

export class Driver {
  #process; #waiting = new Map(); #ids = 0; #gone = null;

  constructor() {
    const [program, ...args] = findProgram();
    this.#process = spawn(program, args, { stdio: ["pipe", "pipe", "ignore"], windowsHide: true });
    readline.createInterface({ input: this.#process.stdout }).on("line", (line) => {
      const answer = JSON.parse(line);
      this.#waiting.get(answer.id)?.(answer);
      this.#waiting.delete(answer.id);
    });
    const gone = (why) => {
      this.#gone ??= why;
      for (const done of this.#waiting.values()) done({ ok: false, error: this.#gone });
      this.#waiting.clear();
    };
    this.#process.on("error", (error) => gone(`the preview program can't start: ${error.message}`));
    this.#process.on("exit", (code) => gone(`the preview program stopped (code ${code})`));
    this.#process.stdin.on("error", () => {}); // reported by "exit"
  }

  /** Throws when the program answers with an error. A page stuck in an endless loop never answers, hence the limit. */
  async request(op, fields = {}, seconds = 20) {
    if (this.#gone) throw new Error(this.#gone);
    const id = ++this.#ids;
    const answer = await new Promise((done) => {
      const limit = setTimeout(() => {
        this.#waiting.delete(id);
        this.#process.kill();
        done({ ok: false, error: `the UI didn't answer for ${seconds} s. Is there an endless loop, or an $effect that keeps triggering itself?` });
      }, seconds * 1000);
      this.#waiting.set(id, (value) => { clearTimeout(limit); done(value); });
      this.#process.stdin.write(`${JSON.stringify({ id, op, ...fields })}\n`);
    });
    if (!answer.ok) throw Object.assign(new Error(answer.error), { log: answer.log });
    return answer;
  }

  close() {
    if (!this.#gone) this.#process.stdin.end(`${JSON.stringify({ id: ++this.#ids, op: "close" })}\n`);
  }
}
