// Turns a checked project into a package.
import fs from "node:fs";
import path from "node:path";
import { fileURLToPath, pathToFileURL } from "node:url";
import { TraceMap, originalPositionFor } from "@jridgewell/trace-mapping";
import * as acorn from "acorn";
import * as csstree from "css-tree";
import esbuild from "esbuild";
import MagicString from "magic-string";
import { compile, compileModule, parse } from "../svelte.mjs";
import { rewriteDirectives, setProperties } from "./directives.mjs";
import { keepComponentState, keepModuleState } from "./keep.mjs";
import { writePackage } from "./package.mjs";

const KIT = path.resolve(import.meta.dirname, "../..");
export const VERSION = JSON.parse(fs.readFileSync(path.join(KIT, "package.json"), "utf8")).version;

/**
 * @returns {Promise<{ bytes: Buffer, id: string, rules: object[], readable: (text: string) => string }>}
 * rules: where each CSS rule came from, in the order of web/ui.css. readable: puts source positions into a stack trace.
 */
export async function build(project) {
  const [web, engine] = await Promise.all([bundle(project, "web"), bundle(project, "engine")]);
  const base = fs.readFileSync(path.join(KIT, "web/base.css"), "utf8");
  const files = [
    { path: "web/index.html", bytes: fs.readFileSync(path.join(KIT, "web/index.html")) },
    { path: "web/base.css", bytes: base }, { path: "web/ui.css", bytes: forBrowsers(web.css) }, { path: "web/ui.js", bytes: web.js },
    { path: "engine/ui.css", bytes: `${base}\n${web.css}` }, { path: "engine/ui.js", bytes: engine.js },
    ...web.assets,
    ...project.files.map(({ name, text }) => ({ path: `src/${name}`, bytes: text })),
    ...project.assets.map((name) => ({ path: `src/${name}`, bytes: fs.readFileSync(path.join(project.root, name)) })),
  ];
  const header = { name: project.name, created: new Date().toISOString(), kit: VERSION, contract: project.contract.hash, uses: usedMembers(project) };
  return { ...writePackage(header, files), rules: web.rules, readable: (text) => readableStack(text, { web: web.map, engine: engine.map }, project.files) };
}

/**
 * What one of the browsers only knows by another name. WebKit has no `app-region` at all, but a custom property isn't
 * forgotten, and the runtime looks for that one there.
 */
const forBrowsers = (css) => css.replace(/-webkit-(?=backdrop-filter\s*:)/g, "").replace(/(^|[{;"'`\s])user-select(\s*:\s*[^;}"'`]+)/g, "$1-webkit-user-select$2;user-select$2").replace(/(^|[{;"'`\s])((?:-webkit-)?app-region)(\s*:\s*[^;}"'`]+)/g, "$1$2$3;--app-region$3");

/** @param {"web" | "engine"} target a web view, or our own engine */
async function bundle(project, target) {
  const styles = new Map();
  const result = await esbuild.build({
    entryPoints: [path.join(KIT, target, "main.js")], bundle: true, format: "iife", minify: true, write: false, outfile: path.join(KIT, target, "ui.js"), absWorkingDir: KIT,
    sourcemap: "external", sourcesContent: false, target: target === "web" ? ["chrome120", "safari17"] : "es2023", conditions: ["browser", "svelte", "production"],
    loader: { ".svg": "file", ".png": "file", ".jpg": "file", ".webp": "file" }, assetNames: "../assets/[name]-[hash]", publicPath: "",
    define: { "process.env.NODE_ENV": '"production"' }, logLevel: "silent", legalComments: "none", plugins: [sources(project, target, styles)],
  });
  const output = (end) => result.outputFiles.find((f) => f.path.endsWith(end));
  const css = [], rules = [];
  for (const { name } of project.files) if (styles.has(name)) {
    const style = styles.get(name);
    css.push(style.code);
    rules.push(...ruleOrigins(style, name));
  }
  return {
    js: output("ui.js").contents, css: css.join("\n"), rules, map: new TraceMap(output("ui.js.map").text),
    assets: result.outputFiles.filter((f) => /[\\/]assets[\\/]/.test(f.path)).map((f) => ({ path: `assets/${path.basename(f.path)}`, bytes: f.contents })),
  };
}

/**
 * Lets esbuild read Svelte files and the names that only exist here: "host", "ui", "dia:...".
 *
 * The project's own files have the namespace "project". For ordinary files esbuild lists every folder above them, which takes
 * seconds if one of those is a big temp folder.
 */
function sources(project, target, styles) {
  const inside = new Map(project.files.map((f) => [path.join(project.root, f.name), f]));
  const { data, streams, commands } = project.contract;
  const names = { data: Object.keys(data), streams: Object.fromEntries(Object.entries(streams).map(([n, s]) => [n, s.length])), commands: Object.fromEntries(Object.entries(commands).map(([n, c]) => [n, c.returns !== null])) };
  return {
    name: "diastole",
    setup(b) {
      const at = (file) => () => ({ path: path.join(KIT, file) });
      const folder = (args) => (args.namespace === "project" ? undefined : path.dirname(args.path));
      b.onResolve({ filter: /^host$/ }, at("web/host.svelte.js"));
      b.onResolve({ filter: /^ui$/ }, at(`${target}/ui.svelte.js`));
      b.onResolve({ filter: /^dia:keep$/ }, at("web/keep.svelte.js"));
      b.onResolve({ filter: /^dia:renderer$/ }, at("engine/tree.js"));
      b.onResolve({ filter: /^dia:app$/ }, () => ({ path: path.join(project.root, "App.svelte"), namespace: "project" }));
      b.onResolve({ filter: /^dia:contract$/ }, () => ({ path: "contract", namespace: "dia" }));
      b.onLoad({ filter: /.*/, namespace: "dia" }, () => ({ contents: JSON.stringify(names), loader: "json" }));
      // Exactly the files that were checked, whatever happened on disk since.
      b.onResolve({ filter: /^\./, namespace: "project" }, ({ path: wanted, importer }) => {
        const file = path.resolve(path.dirname(importer), wanted), found = ["", ".ts", ".svelte.ts"].map((end) => file + end).find((name) => inside.has(name));
        return { path: found ?? file, namespace: "project" };
      });
      b.onLoad({ filter: /\.(svg|png|jpg|webp)$/, namespace: "project" }, (args) => ({ contents: fs.readFileSync(args.path), loader: "file" }));
      // The project has no node_modules: packages always come from the kit.
      b.onResolve({ filter: /^(svelte|esm-env|clsx|devalue|esrap)(\/|$)/ }, (args) => (args.pluginData?.ours ? undefined : b.resolve(args.path, { kind: args.kind, resolveDir: KIT, pluginData: { ours: true } })));
      b.onLoad({ filter: /\.svelte$/ }, (args) => {
        const file = inside.get(args.path), name = file?.name ?? path.basename(args.path);
        const out = compileComponent(file?.text ?? fs.readFileSync(args.path, "utf8"), { name, path: args.path, target, keep: file !== undefined });
        if (file && out.css) styles.set(name, out.css);
        return { contents: out.js, loader: "js", resolveDir: folder(args) };
      });
      b.onLoad({ filter: /\.svelte\.(js|ts)$/ }, async (args) => {
        const file = inside.get(args.path);
        const text = file ? keepModuleState(file.text, file.name) : fs.readFileSync(args.path, "utf8");
        const js = args.path.endsWith(".ts") ? (await esbuild.transform(text, { loader: "ts", target: "esnext", tsconfigRaw: { compilerOptions: { verbatimModuleSyntax: true } } })).code : text;
        return { contents: compileModule(js, { filename: args.path, generate: "client", dev: false }).js.code, loader: "js", resolveDir: folder(args) };
      });
      b.onLoad({ filter: /\.ts$/ }, (args) => (inside.has(args.path) ? { contents: inside.get(args.path).text, loader: "ts" } : undefined));
    },
  };
}

function compileComponent(source, { name, path: file, target, keep }) {
  const text = new MagicString(source, { filename: file }), tree = parse(source, { modern: true });
  if (keep) keepComponentState(text, tree, name);
  setProperties(text, tree);
  if (target === "web") inlineStyles(text, tree);
  if (target === "engine") rewriteDirectives(text, tree);
  const { js, css } = compile(text.toString(), {
    filename: file, generate: "client", css: "external", runes: true, dev: false, cssHash: ({ hash }) => `svelte-${hash(name)}`,
    sourcemap: text.generateMap({ source: file, hires: true }), ...(target === "engine" && { fragments: "tree", experimental: { customRenderer: "dia:renderer" } }),
  });
  const code = target === "engine" && /dia-animate/.test(js.code) ? allowMoves(js.code) : js.code;
  return { js: `${code}\n//# sourceMappingURL=${js.map.toUrl()}`, css: css && { code: css.code, map: css.map } };
}

/** The same for `style:user-select={x}` and style="user-select: none". */
function inlineStyles(text, tree) {
  const source = text.original;
  (function visit(node) {
    if (!node || typeof node !== "object") return;
    if (Array.isArray(node)) return node.forEach(visit);
    if (node.type === "StyleDirective" && node.value !== true) {
      const other = { "user-select": "-webkit-user-select", "app-region": "--app-region", "-webkit-app-region": "--app-region", "-webkit-backdrop-filter": "backdrop-filter" }[node.name];
      if (other) text.appendLeft(node.end, ` style:${other}${source.slice(node.start + `style:${node.name}`.length, node.end)}`);
    }
    if (node.type === "Attribute" && node.name === "style" && /user-select|app-region|-webkit-/.test(source.slice(node.start, node.end))) text.overwrite(node.start, node.end, forBrowsers(source.slice(node.start, node.end)));
    for (const key in node) if (key !== "parent" && key !== "metadata" && key !== "loc") visit(node[key]);
  })(tree.fragment);
}

/** Sets the flag Svelte puts on `{#each}` when it sees `animate:`, which we had to hide from it. */
function allowMoves(code) {
  const EACH_IS_ANIMATED = 8, changes = [];
  const isCall = (node, name) => node.type === "CallExpression" && node.callee.type === "MemberExpression" && node.callee.object.name === "$" && node.callee.property.name === name;
  (function visit(node, each) {
    if (!node || typeof node !== "object") return;
    if (Array.isArray(node)) return node.forEach((n) => visit(n, each));
    if (node.type === "CallExpression" && isCall(node, "each")) each = node.arguments[1];
    if (each && node.type === "CallExpression" && node.arguments.some((a) => a.type === "Literal" && a.value === "dia-animate")) changes.push(each);
    for (const key in node) visit(node[key], each);
  })(acorn.parse(code, { ecmaVersion: "latest", sourceType: "module" }), null);
  const text = new MagicString(code);
  for (const flags of new Set(changes)) text.overwrite(flags.start, flags.end, String(flags.value | EACH_IS_ANIMATED));
  return text.toString(); // numbers of the same length or one longer: the source map stays right to within a character
}

/** Source position of every style rule, in document order: the page finds rules by number. */
function ruleOrigins({ code, map }, file) {
  const trace = map && new TraceMap(map), rules = [];
  csstree.walk(csstree.parse(code, { positions: true, parseValue: false, parseCustomProperty: false }), {
    visit: "Rule",
    enter(node) {
      if (this.atrule && /keyframes$/.test(this.atrule.name)) return;
      const { line, column } = node.loc.start, origin = trace && originalPositionFor(trace, { line, column: column - 1 });
      rules.push({ file, line: origin?.line ?? 0 });
    },
  });
  return rules;
}

/** Which members of the app this UI touches. When `app` is used as a value we can't know, so it's all of them. */
function usedMembers({ files, contract }) {
  const all = { data: Object.keys(contract.data), streams: Object.keys(contract.streams), commands: Object.keys(contract.commands) };
  const used = new Set();
  for (const { text } of files) {
    if (!/from\s+["']host["']/.test(text)) continue;
    const code = text.replace(/import[^;]*?from\s+["']host["'];?/g, "").replace(/\/\*[\s\S]*?\*\/|(^|\s)\/\/.*$/gm, "$1");
    for (const [, name] of code.matchAll(/\bapp\s*\??\.\s*(\w+)/g)) used.add(name);
    if (/\bapp\b(?!\s*\??\.\s*\w|["'\w-])/.test(code.replace(/["'`][^"'`\n]*["'`]/g, ""))) return all;
  }
  return Object.fromEntries(Object.entries(all).map(([kind, names]) => [kind, names.filter((n) => used.has(n))]));
}

/** Turns the positions in a stack trace into source positions, and leaves out frames from inside the kit or Svelte. */
function readableStack(text, maps, files) {
  return text.split("\n").flatMap((line) => {
    const place = /(engine\/)?ui\.js:(\d+):(\d+)\)?/.exec(line);
    if (!place) return [line];
    const at = originalPositionFor(place[1] ? maps.engine : maps.web, { line: Number(place[2]), column: Number(place[3]) - 1 });
    const name = at.source && path.basename(at.source.startsWith("file:") ? fileURLToPath(at.source) : at.source);
    return name && files.some((f) => path.basename(f.name) === name) ? [`    at ${name}:${at.line}:${at.column + 1}`] : [];
  }).join("\n");
}
