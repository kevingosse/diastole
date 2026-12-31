#!/usr/bin/env node
// The command line. `diastole` alone prints the help.
import fs from "node:fs";
import path from "node:path";

const HELP = `diastole: write a UI for a running app, see it, and put it in place without restarting the app

  diastole guide                     start here: how to write a UI, and what this app offers
  diastole pull                      get the running app's types, current data, and the sources of its UI
  diastole check                     find every mistake, with fixes
  diastole shot [options]            draw it to a picture (checks first)
  diastole explain ".selector"       why an element has its size, place, visibility and styles
  diastole push                      put it in the running app. Kept only if it really works there
  diastole rollback                  bring back the previous UI        diastole reset    the built-in one
  diastole live --out live.png       a picture of the running app      diastole log      what its UI logged
  diastole perf                      frame rate, CPU and memory of the running UI

A UI is a folder with an App.svelte. Commands use the current folder, or the one given as last argument.

shot options
  --out shot.png            where to write the picture
  --size 900x600            window size
  --do "click .play; type .search blue; hover .card; key Escape; drag .seek 0.7; scroll .list 400; wait 300; set playing false"
                            done in order, before the picture. Also dblclick and rightclick. A target is a selector, or
                            a text or label in quotes: click "Add to queue". An exact one wins, else it's the first that contains it. \`drag .a .b\` drags to another element, \`drag .a 40,-10\` by
                            an offset. \`hold\` is a drag that doesn't let go, to see the middle of it; \`drop\` lets go. \`set\` changes the app's data, to see another situation.
                            The picture shows the result, when all motion is over, or 1 s later. With \`wait\` at the end, it shows that moment
  --at 0,60,120,240,400     several pictures in one, this many ms after the last action: judge motion frame by frame
  --settle 0                ms to wait before the first action. With --at, 0 shows the opening animation
  --clip ".sidebar"         only this element
  --scale 2                 twice as many pixels, for details
  --dark, --light           as if the user had chosen that in the system
  --reduced-motion          as if the user wanted less motion
explain takes --size, --do, --settle, --dark, --light and --reduced-motion too.

for the app's author
  diastole contract app.host.ts --out contract.json     what the app offers its UIs, as the file the runtime reads
  diastole build --out ui.dia                           the UI as a package, to ship with the app`;

const NUMBER = (text) => Number(text), LIST = (text) => text.split(",").map(Number), SIZE = (text) => text.split(/[x,]/).map(Number);
const OPTIONS = { out: String, size: SIZE, scale: NUMBER, do: String, at: LIST, settle: NUMBER, clip: String, dark: null, light: null, "reduced-motion": null, app: String, seconds: NUMBER, sources: null };

async function main([name, ...args]) {
  const { options, rest } = readOptions(args);
  if (name === "mcp") return (await import("./mcp.mjs")).serve();
  const commands = await import("./commands.mjs");
  if (!name || !Object.hasOwn(commands, name)) {
    console.log(name && !/^(--)?help$/.test(name) ? `there is no command '${name}'\n\n${HELP}` : HELP);
    return name && !/^(--)?help$/.test(name) ? 2 : 0;
  }
  if (name === "explain") options.selector = rest.shift() ?? usage("explain needs a selector: diastole explain \".sidebar\"");
  if (name === "contract") options.file = rest.shift() ?? usage("contract needs the file: diastole contract app.host.ts --out contract.json");
  options.folder = rest[0];
  const { ok, text, image } = await commands[name](options);
  if (text) console.log(text);
  if (image) {
    const out = path.resolve(options.out ?? `${name}.png`);
    fs.writeFileSync(out, image);
    console.log(`wrote ${out}`);
  }
  return ok ? 0 : 1;
}

function readOptions(args) {
  const options = {}, rest = [];
  while (args.length) {
    const arg = args.shift();
    if (!arg.startsWith("--")) { rest.push(arg); continue; }
    const name = arg.slice(2);
    if (!Object.hasOwn(OPTIONS, name)) usage(`there is no option ${arg}`);
    options[name] = OPTIONS[name] ? OPTIONS[name](args.shift() ?? usage(`${arg} needs a value`)) : true;
  }
  return { options, rest };
}

function usage(message) {
  console.log(`${message}\n\n${HELP}`);
  process.exit(2);
}

try {
  process.exitCode = await main(process.argv.slice(2));
} catch (error) {
  // Errors we expect have names of their own. Anything else is a bug in the kit, and its stack helps.
  console.log(/^(ProjectError|ContractError|AppError)$/.test(error.constructor.name) ? error.message : `the kit itself failed: ${error.stack}`);
  process.exitCode = 1;
}
const { closeTypeChecker } = await import("./check/types.mjs");
closeTypeChecker();
