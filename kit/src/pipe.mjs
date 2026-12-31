// Talks to running apps through their control pipe. The protocol is in docs/architecture.md.
import fs from "node:fs";
import net from "node:net";
import os from "node:os";
import path from "node:path";

const FOLDER = path.join(process.platform === "win32" ? process.env.LOCALAPPDATA : process.platform === "darwin" ? path.join(os.homedir(), "Library/Application Support") : path.join(os.homedir(), ".local/share"), "Diastole/running");
export class AppError extends Error {}

/** Every app that currently accepts UIs: { app, pid, pipe, title }. */
export function runningApps() {
  if (!fs.existsSync(FOLDER)) return [];
  return fs.readdirSync(FOLDER).filter((f) => f.endsWith(".json")).flatMap((file) => {
    try {
      const app = JSON.parse(fs.readFileSync(path.join(FOLDER, file), "utf8"));
      process.kill(app.pid, 0); // throws when that process is gone
      return [{ ...app, file }];
    } catch { return []; }
  });
}

/** For somebody who has to tell two copies of an app apart. The file was written when the app started. */
const since = (app) => fs.statSync(path.join(FOLDER, app.file)).mtime.toTimeString().slice(0, 5);

export function chooseApp(name) {
  const all = runningApps(), apps = all.filter((a) => !name || a.app === name || String(a.pid) === name);
  if (!apps.length) throw new AppError(`${name ? `${name} isn't running, or doesn't accept UIs` : "no app that accepts UIs is running"}. Nothing was sent or changed. ${all.length ? `Running: ${all.map((a) => a.app).join(", ")}` : "Start it, then try again. `check` and `shot` work without it"}`);
  if (apps.length > 1) throw new AppError(`several apps are running, choose one with --app: ${apps.map((a) => `${a.app} (or its number ${a.pid}, running since ${since(a)})`).join(", ")}`);
  return apps[0];
}

/** Sends one request and returns the answer's fields. */
export function ask(app, op, fields = {}, seconds = 30) {
  return new Promise((resolve, reject) => {
    const socket = net.connect(app.pipe);
    let text = "";
    const limit = setTimeout(() => { socket.destroy(); reject(new AppError(`${app.title} didn't answer for ${seconds} s`)); }, seconds * 1000);
    socket.setEncoding("utf8");
    socket.on("connect", () => socket.write(`${JSON.stringify({ id: 1, op, ...fields })}\n`));
    socket.on("data", (part) => {
      text += part;
      if (!text.includes("\n")) return;
      clearTimeout(limit);
      socket.end();
      const answer = JSON.parse(text.slice(0, text.indexOf("\n")));
      if (answer.ok) resolve(answer);
      else reject(new AppError(answer.error));
    });
    socket.on("error", (error) => { clearTimeout(limit); reject(new AppError(`can't reach ${app.title}: ${error.message}`)); });
  });
}
