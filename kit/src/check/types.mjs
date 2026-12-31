// Strict TypeScript checking of scripts and markup, against the contract and the kit's own element types.
import fs from "node:fs";
import path from "node:path";
import { createRequire } from "node:module";
import { TraceMap, originalPositionFor } from "@jridgewell/trace-mapping";
import { svelte2tsx } from "svelte2tsx/tsgo";
import { API } from "typescript/sync";
import { createFileSystemWithLib } from "typescript/fs";
import { hostTypes } from "../contract.mjs";

const require = createRequire(import.meta.url);
const KIT = path.resolve(import.meta.dirname, "../..");
const ROOT = "C:/ui/"; // a folder that exists only in memory
// The compiler service takes enum values as numbers: ES2023, ESNext, Bundler.
const OPTIONS = {
  strict: true, noEmit: true, target: 10, module: 99, moduleResolution: 100, lib: ["lib.es2023.d.ts"], types: [], skipLibCheck: true,
  allowImportingTsExtensions: true, verbatimModuleSyntax: false, noUncheckedIndexedAccess: false, allowArbitraryExtensions: true, noFallthroughCasesInSwitch: true,
};

// TypeScript's own declarations lie next to its program. The program knows its folder by the long name, also when Windows
// gave us a short one like C:\Users\SOMEBO~1.
const { platform, arch } = process, program = createRequire(require.resolve("typescript/package.json")).resolve(`@typescript/typescript-${platform}-${arch}/package.json`);
const LIBRARY = path.join(path.dirname(fs.realpathSync.native(program)), "lib");

let ambient;
function ambientFiles() {
  ambient ??= [
    ...["dom", "elements", "ui"].map((name) => [`types/${name}.d.ts`, fs.readFileSync(path.join(KIT, `types/${name}.d.ts`), "utf8")]),
    ["types/svelte.d.ts", fs.readFileSync(require.resolve("svelte/package.json").replace("package.json", "types/index.d.ts"), "utf8")],
    ["types/shims.d.ts", fs.readFileSync(require.resolve("svelte2tsx/package.json").replace("package.json", "svelte-shims-v4.d.ts"), "utf8")],
  ];
  return ambient;
}

let compiler;
/** Ends the compiler process that `checkTypes` keeps for the next call. */
export function closeTypeChecker() {
  compiler?.close();
  compiler = undefined;
}

/**
 * @param {{ name: string, text: string }[]} files relative names, .svelte and .ts
 * @returns problems as { file, line, column, code, message, length }
 */
export async function checkTypes(files, contract) {
  const converted = new Map();
  await Promise.all(files.map(async ({ name, text }) => {
    if (!name.endsWith(".svelte")) return converted.set(name, { text });
    const { code, map } = await svelte2tsx(text, { filename: name, isTsFile: true, mode: "ts", version: "5.63.1" });
    converted.set(`${name}.ts`, { text: code, component: name, map: new TraceMap(JSON.parse(map.toString())) });
  }));
  const entries = [...ambientFiles(), ["types/host.d.ts", hostTypes(contract)], ...[...converted].map(([name, { text }]) => [name, text])];
  compiler ??= new API({});
  const snapshot = compiler.createSnapshot({
    fileSystem: createFileSystemWithLib(entries.map(([name, text]) => [ROOT + name, text]), { defaultLibraryPath: LIBRARY }),
    createPrograms: [{ rootFiles: entries.map(([name]) => ROOT + name), compilerOptions: OPTIONS }],
  });
  try {
    const program = snapshot.operation.createdPrograms[0];
    const problems = [];
    for (const [name, file] of converted) {
      const id = ROOT + name;
      for (const d of [...program.getSyntacticDiagnostics(id), ...program.getSemanticDiagnostics(id)]) {
        const problem = place(d, name, file);
        if (problem) problems.push(problem);
      }
    }
    return problems;
  } finally {
    snapshot.dispose();
  }
}

function place(diagnostic, name, file) {
  const start = diagnostic.pos ?? diagnostic.start;
  if (insideIgnored(file.text, start)) return;
  const before = file.text.slice(0, start);
  // Svelte calls transitions with their direction as the third argument. svelte2tsx leaves that out.
  if (diagnostic.code === 2554 && /__sveltets_2_ensureTransition\(\s*$/.test(before) && /^Expected 3 arguments/.test(flatten(diagnostic))) return;
  let line = before.split("\n").length, column = start - before.lastIndexOf("\n");
  if (file.map) {
    const original = originalPositionFor(file.map, { line, column: column - 1 });
    if (original.line == null) return;
    line = original.line;
    column = original.column + 1;
  }
  return { file: file.component ?? name, line, column, code: `TS${diagnostic.code}`, message: flatten(diagnostic) };
}

/** svelte2tsx marks code it invented; errors in there mean nothing to the author. */
function insideIgnored(text, at) {
  const open = text.lastIndexOf("/*Ωignore_startΩ*/", at);
  return open >= 0 && text.indexOf("/*Ωignore_endΩ*/", open) > at;
}

function flatten(d, depth = 0) {
  const text = d.text ?? d.messageText ?? d.message ?? "";
  if (typeof text === "object") return flatten(text, depth);
  const chain = d.messageChain ?? d.next ?? [];
  return depth < 2 && chain.length ? `${text} ${flatten(chain[0], depth + 1)}` : text;
}
