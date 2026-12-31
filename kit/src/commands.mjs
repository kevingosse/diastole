// Everything the kit can do. Each command returns { ok, text, image? }: the command line and the MCP server only pass it on.
import fs from "node:fs";
import os from "node:os";
import path from "node:path";
import { setTimeout as sleep } from "node:timers/promises";
import { checkValue } from "./check/css.mjs";
import { check as checkProject, formatProblems } from "./check/index.mjs";
import { build as compile } from "./compile/index.mjs";
import { readPackage } from "./compile/package.mjs";
import { hostTypes, readContract } from "./contract.mjs";
import { ask, chooseApp } from "./pipe.mjs";
import { describe } from "./preview/explain.mjs";
import { ActionError, Session } from "./preview/session.mjs";
import { ProjectError, findUp, openProject, sampleData } from "./project.mjs";

const KIT = path.resolve(import.meta.dirname, "..");
const done = (...lines) => ({ ok: true, text: lines.flat().filter(Boolean).join("\n") });
const failed = (...lines) => ({ ok: false, text: lines.flat().filter(Boolean).join("\n") });

export async function guide({ folder }) {
  const text = fs.readFileSync(path.join(KIT, "GUIDE.md"), "utf8");
  try {
    return done(text, "## This app\n", "What `import { app } from \"host\"` gives you:\n", "```ts", hostTypes(openContract(folder)).trim(), "```");
  } catch (error) {
    if (!(error instanceof ProjectError)) throw error;
    return done(text, "## This app\n", `Unknown so far: ${error.message}.`);
  }
}

/** Checks, and compiles when nothing is wrong. */
async function prepare(folder) {
  const project = openProject(folder), problems = await checkProject(project);
  const errors = problems.filter((p) => p.level === "error").length, warnings = problems.length - errors;
  const text = formatProblems(problems);
  if (errors) return { failure: failed(text, `\n${count(errors, "error")}, ${count(warnings, "warning")}. Nothing was drawn or sent.`) };
  return { project, warnings: text, summary: `ok: ${count(project.files.length, "file")}, ${warnings ? count(warnings, "warning") : "no warnings"}` };
}

export async function check({ folder }) {
  const { failure, warnings, summary } = await prepare(folder);
  return failure ?? done(warnings, summary);
}

/** Opens a preview, lets it settle and runs the actions. `use` gets the session. */
async function preview(options, use) {
  const { failure, project, warnings, summary } = await prepare(options.folder);
  if (failure) return failure;
  const built = await compile(project), session = new Session();
  const app = readUp(project.root, ".diastole/app.json") ?? {};
  try {
    await session.open(built, {
      data: { ...sampleData(project), ...options.data }, mock: project.contract.mock ?? findMock(project.root),
      streams: Object.fromEntries(Object.entries(project.contract.streams).map(([name, { length }]) => [name, Array(length).fill(0)])),
      size: options.size ?? app.size ?? [1200, 800], scale: options.scale ?? 1,
      look: { ...((options.dark || options.light) && { "prefers-color-scheme": options.dark ? "dark" : "light" }), ...(options["reduced-motion"] && { "prefers-reduced-motion": "reduce" }) },
    });
    await session.advance(options.settle ?? 1500, true);
    try {
      await (options.at ? session.act(options.do ?? "") : session.actAndRest(options.do ?? ""));
    } catch (error) {
      if (!(error instanceof ActionError)) throw error;
      return { ...failed(warnings, await session.collect(), error.message, "The picture shows the UI at that moment."), image: await session.shoot([0]) };
    }
    return await use(session, built, [warnings, summary]);
  } catch (error) {
    if (error instanceof ActionError) return failed(warnings, session.notes, error.message);
    return failed(warnings, session.notes, `the UI failed in the preview: ${built.readable(error.message)}`);
  } finally {
    session.close();
  }
}

export function shot(options) {
  return preview(options, async (session, _, head) => {
    const image = await session.shoot(options.at ?? [0], options.clip);
    const lint = (await session.page("lint()")).map(({ kind, what, text }) => `${kind}: ${what} ${text}`);
    lint.push(...(await session.page("styles()")).flatMap((style) => ignored(style, style.what)).slice(0, 8));
    return { ...done(head, await session.collect(), lint), image };
  });
}

export function explain(options) {
  return preview(options, async (session, built) => {
    const found = await session.page(`explain(${JSON.stringify(options.selector)})`);
    if (found.error) return failed(session.notes, found.error, found.hint);
    return done(session.notes.filter((n) => /^(PROBLEM|error)/.test(n)), describe(found, built.rules), found.given.flatMap((style) => ignored(style)));
  });
}

/** What to say about a style that the browser drops, as a list of one line or none. */
function ignored(style, what) {
  const problem = checkValue(style);
  return problem ? [`ignored style: ${what ? `${what} ` : ""}${problem.message}${problem.fix ? ` (${problem.fix})` : ""}`] : [];
}

export async function push(options) {
  const app = chooseApp(options.app), { failure, project, warnings } = await prepare(options.folder);
  if (failure) return failure;
  const built = await compile(project), file = path.join(project.root, ".diastole", `${project.name}.dia`);
  fs.mkdirSync(path.dirname(file), { recursive: true });
  fs.writeFileSync(file, built.bytes);
  const answer = await ask(app, "push", { path: file });
  const log = (answer.log ?? []).map((line) => built.readable(typeof line === "string" ? line : `${line.l}: ${line.m}`));
  if (answer.result !== "swapped") return failed(warnings, log, `${app.title} refused this UI and kept the one it had: ${built.readable(answer.reason ?? "")}`);
  return done(warnings, log, `${app.title} now shows this UI (${answer.ms} ms).${answer.stateReset ? " Its view state started fresh: the old one didn't fit." : ""}`, "`diastole rollback` brings the previous one back.");
}

/** Gets everything needed to work on a running app's UI: contract, types, current data, and the UI's sources. */
export async function pull({ folder = ".", app: name, sources }) {
  const app = chooseApp(name), root = path.resolve(folder), own = path.join(root, ".diastole");
  fs.mkdirSync(own, { recursive: true });
  const [info, { data }, running] = [await ask(app, "info"), await ask(app, "data"), await ask(app, "pull")];
  const save = (file, value) => fs.writeFileSync(path.join(own, file), typeof value === "string" ? value : JSON.stringify(value, null, 1));
  save("contract.json", info.contract);
  save("data.json", data);
  save("app.json", { app: info.app, size: info.size, scale: info.scale });
  save("host.d.ts", hostTypes(info.contract));
  const { header, files } = readPackage(fs.readFileSync(running.path)), written = [], kept = [];
  for (const [file, bytes] of files) {
    if (!file.startsWith("src/")) continue;
    const target = path.resolve(root, file.slice(4));
    if (path.relative(root, target).startsWith("..")) continue; // a package can't write outside the folder
    if (fs.existsSync(target) && !sources && !fs.readFileSync(target).equals(bytes)) { kept.push(file.slice(4)); continue; }
    fs.mkdirSync(path.dirname(target), { recursive: true });
    fs.writeFileSync(target, bytes);
    written.push(file.slice(4));
  }
  return done(`${app.title} runs the UI '${header.name}'.`, written.length && `Its sources are in ${root}: ${written.join(", ")}`, kept.length && `Left alone, because yours differ: ${kept.join(", ")}. Add --sources to overwrite them.`, "The app's types are in .diastole/host.d.ts and its current data, used by previews, in .diastole/data.json.");
}

export async function rollback({ app: name }) {
  const app = chooseApp(name);
  await ask(app, "rollback");
  return done(`${app.title} is back to its previous UI.`);
}

export async function reset({ app: name }) {
  const app = chooseApp(name);
  await ask(app, "reset");
  return done(`${app.title} is back to its built-in UI.`);
}

export async function log({ app: name }) {
  const app = chooseApp(name), { log: lines } = await ask(app, "log", { since: 0 }), { history } = await ask(app, "info");
  const time = (ago) => new Date(Date.now() - ago).toTimeString().slice(0, 8), ui = (id) => { const known = history.find((h) => h.id === id); return known ? `  [${known.name}]` : ""; };
  return done(lines.length ? lines.slice(-60).map((line) => `${time(line.ago)} ${line.l}: ${line.m}${ui(line.ui)}`) : "the log is empty");
}

/** Asks the UI on screen. If it fails before it answers, the error also says what is on screen now. */
async function askUi(app, ...request) {
  const { current: asked } = await ask(app, "info");
  try {
    return await ask(app, ...request);
  } catch (error) {
    for (let i = 0; i < 30; i++, await sleep(100)) {
      const { current } = await ask(app, "info");
      if (!current || current.reason) continue; // the next one is on its way
      if (current.id !== asked?.id) error.message += `. ${app.title} shows the UI "${current.name}" again`;
      break;
    }
    throw error;
  }
}

/** A picture of the live window, which may show things the sample data doesn't. */
export async function live({ app: name }) {
  const app = chooseApp(name), file = path.join(fs.mkdtempSync(path.join(os.tmpdir(), "diastole-live-")), "live.png");
  try {
    await askUi(app, "capture", { path: file });
    return { ...done(`${app.title}, as it looks now.`), image: fs.readFileSync(file) };
  } finally {
    fs.rmSync(path.dirname(file), { recursive: true, force: true });
  }
}

export async function perf({ app: name, seconds = 3 }) {
  const app = chooseApp(name), p = await askUi(app, "perf", { ms: seconds * 1000 }, seconds + 15);
  if (p.screensAsleep) return done(`${app.title}, over ${seconds} s: ${p.cpuPercent} % of one CPU core, ${p.memoryMB} MB.`, "How smooth it is can't be measured now: the computer's screens are off or it's locked, so the system takes only a few frames per second from any app.");
  return done(`${app.title}, over ${seconds} s: ${p.fps} frames per second, a frame takes ${p.frameMsMedian} ms (${p.frameMsP95} ms for the slowest 5 %), ${p.cpuPercent} % of one CPU core, ${p.memoryMB} MB.`, p.frameMsP95 > 20 && "It isn't smooth. Usual causes: large blurs, canvases that draw while nothing changes (give paint() its second argument), and $effect loops.");
}

/** For app authors: turns app.host.ts, and app.mock.ts when there is one, into the contract file the app hands to the runtime. */
export async function contract({ file, out }) {
  const result = readContract(fs.readFileSync(file, "utf8")), mock = findMock(path.dirname(path.resolve(file)));
  const target = out ?? path.join(path.dirname(file), "contract.json");
  fs.writeFileSync(target, JSON.stringify(mock ? { ...result, mock } : result));
  return done(`wrote ${target}: ${count(Object.keys(result.data).length, "data member")}, ${count(Object.keys(result.streams).length, "stream")}, ${count(Object.keys(result.commands).length, "command")}${mock ? ", with app.mock.ts for previews" : ""}`);
}

/** For app authors: writes the package an app is shipped with, as its built-in UI. */
export async function build({ folder, out }) {
  const { failure, project, warnings, summary } = await prepare(folder);
  if (failure) return failure;
  const { bytes } = await compile(project), target = path.resolve(out ?? `${project.name}.dia`);
  fs.mkdirSync(path.dirname(target), { recursive: true });
  fs.writeFileSync(target, bytes);
  return done(warnings, summary, `wrote ${target}, ${Math.round(bytes.length / 1024)} KB`);
}

function openContract(folder) {
  const { contract: c } = openProject(folder, { empty: true });
  return c;
}
const findMock = (root) => { const file = findUp(root, "app.mock.ts"); return file && fs.readFileSync(file, "utf8"); };
const readUp = (root, name) => { const file = findUp(root, name); return file && JSON.parse(fs.readFileSync(file, "utf8")); };
const count = (n, what) => `${n} ${what}${n === 1 ? "" : "s"}`;
