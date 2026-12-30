// The standalone kit: one folder, in any place, on a PC without Node.js.
import assert from "node:assert/strict";
import { execFileSync, spawnSync } from "node:child_process";
import fs from "node:fs";
import os from "node:os";
import path from "node:path";
import { test } from "node:test";
import { setTimeout as sleep } from "node:timers/promises";

test("the standalone kit works without Node.js", { skip: process.platform !== "win32" }, async () => {
  const folder = fs.mkdtempSync(path.join(os.tmpdir(), "diastole kit ")), out = path.join(folder, "tools");  // with a space, like "Program Files"
  try {
    execFileSync(process.execPath, [path.resolve(import.meta.dirname, "../pack.mjs"), out]);
    fs.writeFileSync(path.join(folder, "App.svelte"), `<script lang="ts">let n = $state(0);</script>\n<button onclick={() => n++}>Count "up"</button><output>{n}</output>`);
    fs.writeFileSync(path.join(folder, "app.host.ts"), "export interface App { readonly title: string }");
    fs.writeFileSync(path.join(folder, "app.data.json"), '{ "title": "x" }');
    const { SystemRoot, TEMP, LOCALAPPDATA } = process.env;
    const run = (...args) => {
      const { status, stdout, stderr } = spawnSync(path.join(out, "diastole.exe"), args, { cwd: folder, encoding: "utf8", env: { PATH: `${SystemRoot}\\System32`, SystemRoot, TEMP, LOCALAPPDATA } });
      return { status, said: stdout + stderr };
    };
    assert.match(run("guide").said, /# Writing a UI for a running app/);
    assert.deepEqual([run("check").status, run("nonsense").status], [0, 2]);
    const shot = run("shot", "--do", `click 'Count "up"'`, "--out", "one two.png");
    assert.equal(shot.status, 0, shot.said);
    assert.ok(fs.statSync(path.join(folder, "one two.png")).size > 1000);
    assert.throws(() => execFileSync(process.execPath, [path.resolve(import.meta.dirname, "../pack.mjs"), folder], { stdio: "pipe" }), /has other things in it/);
  } finally {
    // Windows holds on to programs for a moment after they have ended.
    for (let i = 0; ; i++) try { fs.rmSync(folder, { recursive: true, force: true }); break; } catch (error) { if (i === 20) throw error; await sleep(200); }
  }
});
