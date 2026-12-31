// Everything `diastole check` does: syntax, markup, styles, types. Returns problems an agent can act on.
import path from "node:path";
import { compile, parse } from "../svelte.mjs";
import { checkCss, checkInline } from "./css.mjs";
import { checkTypes } from "./types.mjs";
import { nearest } from "./nearest.mjs";
import { spellings } from "../project.mjs";
import { GLOBAL_HINTS, MEMBER_HINTS, MODULES, QUIET_WARNINGS, TAG_HINTS } from "./rules.mjs";

const MUTATORS = new Set(["sort", "reverse", "push", "pop", "shift", "unshift", "splice", "fill", "copyWithin"]);
const COPYING = { sort: "toSorted()", reverse: "toReversed()", splice: "toSpliced()" };

/**
 * @param {{ root: string, files: {name: string, text: string}[], contract: object }} project
 * @returns {Promise<{ level: "error"|"warning", code: string, file: string, line: number, column: number, message: string, fix?: string }[]>}
 */
export async function check(project) {
  let problems = [];
  const styles = [], uses = [];
  let parsed = true;
  for (const file of project.files) {
    const add = (level, code, at, message, fix) => problems.push({ level, code, file: file.name, ...position(file.text, at), message, fix });
    const use = (style) => {
      for (const p of style.problems) add(p.code.startsWith("W_") ? "warning" : "error", p.code, p.at, p.message, p.fix);
      styles.push({ file, add, ...style });
    };
    const ctrl = file.text.search(/\bctrlKey\b/);
    if (ctrl >= 0 && !/\b(metaKey|isMac)\b/.test(file.text)) add("warning", "W_ctrl_key", ctrl, "on macOS, shortcuts use Cmd instead of Ctrl", 'import { isMac } from "ui", then: isMac ? e.metaKey : e.ctrlKey');
    if (!file.name.endsWith(".svelte")) continue;
    let tree;
    try {
      tree = parse(file.text, { modern: true, filename: file.name });
    } catch (error) {
      parsed = false;
      problems.push(svelteProblem("error", file.name, error));
      continue;
    }
    checkMarkup(tree, file.text, add, uses, file.name);
    checkImports(tree, file, project, add);
    if (tree.css) {
      const { start, end } = tree.css.content;
      use(checkCss(file.text.slice(start, end), start));
    }
    for (const type of ["RegularElement", "SvelteElement"]) for (const element of findAll(tree.fragment, type)) for (const attribute of element.attributes)
      if (attribute.type === "StyleDirective" || (attribute.type === "Attribute" && attribute.name === "style")) checkInline(attribute, file.text).forEach(use);
    compileWarnings(file, problems);
  }
  checkNames(styles, uses, problems);
  if (parsed) for (const problem of await checkTypes(project.files, project.contract)) problems.push(explainType(problem, project));
  problems = problems.filter(Boolean);
  return tidy(problems);
}

function compileWarnings(file, problems) {
  try {
    const { warnings } = compile(file.text, { filename: file.name, generate: "client", dev: true, runes: true });
    for (const warning of warnings) {
      if (warning.code === "css_unused_selector") problems.push({ ...svelteProblem("warning", file.name, warning), code: "W_unused_selector", message: `${warning.message.split("\n")[0].replace("Unused CSS selector", "no element here matches")}` });
      else if (!QUIET_WARNINGS.test(warning.code)) problems.push(svelteProblem("warning", file.name, warning));
    }
  } catch (error) {
    problems.push(svelteProblem("error", file.name, error));
  }
}

function svelteProblem(level, file, { code, message, start }) {
  return { level, code: `${level === "error" ? "E" : "W"}_${code ?? "syntax"}`, file, line: start?.line ?? 1, column: (start?.column ?? 0) + 1, message: message.split("\n")[0].replace(/\s*https:\/\/svelte\.dev\S*/, "").replace(/ The browser will 'repair'.*/, "") };
}

function checkMarkup(tree, text, add, uses, file) {
  if (tree.instance && !/lang=["']ts["']/.test(text.slice(tree.instance.start, tree.instance.content.start))) add("error", "E_script", tree.instance.start, "scripts are TypeScript", 'write <script lang="ts">');
  const appNames = new Set();
  walk(tree.instance, visit);
  walk(tree.module, visit);
  walk(tree.fragment, visit);

  function visit(node) {
    switch (node.type) {
      case "ImportDeclaration":
        if (node.source.value === "host") for (const s of node.specifiers) if (s.imported?.name === "app") appNames.add(s.local.name);
        break;
      case "RegularElement":
        if (TAG_HINTS[node.name]) add("error", "E_element", node.start, `<${node.name}> is not supported`, TAG_HINTS[node.name]);
        else if (node.name.includes("-")) add("error", "E_element", node.start, `custom elements are not supported`, "write a component");
        for (const attribute of node.attributes) attributeNames(attribute, node);
        break;
      case "HtmlTag": add("error", "E_html", node.start, "{@html} is not supported", "write markup, or {#each} over the parts"); break;
      case "UseDirective": add("error", "E_action", node.start, "use: is not supported", `write {@attach ${node.name}} (it receives the element and may return a cleanup function)`); break;
      case "OnDirective": add("error", "E_event", node.start, `on:${node.name} is the old syntax`, `write on${node.name}={...}`); break;
      case "SvelteDocument": case "SvelteBody": case "SvelteHead": add("error", "E_element", node.start, "there is no document", "use <svelte:window> for keys and pointer events"); break;
      case "CallExpression": {
        const { callee } = node;
        if (callee.type !== "MemberExpression" || callee.computed || !MUTATORS.has(callee.property.name)) break;
        let base = callee.object;
        if (base.type !== "MemberExpression") break;
        while (base.type === "MemberExpression") base = base.object;
        if (base.type === "Identifier" && appNames.has(base.name)) add("error", "E_app_data", callee.property.start, `.${callee.property.name}() would change the app's own data`, COPYING[callee.property.name] ? `use ${COPYING[callee.property.name]}, which returns a copy` : "call one of the app's commands");
      }
    }
  }

  function attributeNames(attribute, element) {
    if (attribute.type === "StyleDirective" && attribute.name.startsWith("--")) uses.push({ file, defines: attribute.name });
    if (attribute.type === "Attribute" && attribute.name === "style") for (const [, name] of text.slice(attribute.start, attribute.end).matchAll(/(--[\w-]+)\s*:/g)) uses.push({ file, defines: name });
    if (attribute.name === "title" && SVG.test(element.name)) add("error", "E_attribute", attribute.start, "SVG elements have no attribute 'title'", "write <title>text</title> as the first thing inside the element");
    if (attribute.type === "ClassDirective") uses.push({ file, class: attribute.name, at: attribute.start, text });
    if (attribute.type === "Attribute" && attribute.name === "class" && element.type === "RegularElement") {
      const parts = Array.isArray(attribute.value) ? attribute.value : [attribute.value];
      if (parts.every((p) => p.type === "Text")) for (const name of parts.map((p) => p.data).join("").split(/\s+/)) if (name) uses.push({ file, class: name, at: attribute.start, text });
    }
  }
  for (const component of findAll(tree.fragment, "Component")) for (const a of component.attributes) if (a.name?.startsWith("--")) uses.push({ file, defines: a.name });
}

const SVG = /^(svg|g|path|circle|ellipse|rect|line|polyline|polygon|text|tspan|textPath|use)$/;

const outside = (target, file) => target.startsWith(".") && path.posix.join(path.posix.dirname(file), target).startsWith("../");

/** TypeScript takes any import that ends in .svelte or .png for granted. */
function checkImports(tree, { name, text }, { files, assets }, add) {
  const known = [...files.map((f) => f.name), ...assets];
  for (const program of [tree.instance?.content, tree.module?.content]) for (const node of program?.body ?? []) {
    const target = node.type === "ImportDeclaration" && node.source.value;
    if (!target || !target.startsWith(".")) continue;
    const wanted = path.posix.join(path.posix.dirname(name), target);
    if (outside(target, name)) add("error", "E_import", node.source.start, `${target} is outside of this UI`, "a UI is the folder with its App.svelte. Move the file into it");
    else if (/\.(svelte|png|jpg|webp|svg)$/.test(target) && !spellings(wanted).some((s) => known.includes(s))) add("error", "E_import", node.source.start, `there is no file ${target}`, nearest(wanted, known) && `did you mean ./${nearest(wanted, known)}?`);
  }
}

/** Names that lead nowhere are the most common silent failure: classes without a rule, variables nobody sets. */
function checkNames(styles, uses, problems) {
  const defined = new Set(uses.map((u) => u.defines).filter(Boolean));
  const classes = new Set(), keyframes = new Set(), globals = new Set();
  for (const style of styles) {
    style.keyframes.forEach((name) => keyframes.add(name));
    style.globals.forEach((name) => globals.add(name));
    style.defined.forEach((name) => defined.add(name));
    style.classes.forEach((name) => classes.add(name));
  }
  for (const style of styles) {
    for (const { name, at } of style.used) if (!defined.has(name)) style.add("error", "E_css_variable", at, `${name} is never set`, nearest(name, defined) ? `did you mean ${nearest(name, defined)}?` : `set it, or give a fallback: var(${name}, ...)`);
    for (const { name, at } of style.animations) {
      if (globals.has(name) || style.keyframes.has(name)) continue;
      // Svelte gives keyframes a name of their own for each component, and doesn't touch the markup.
      if (style.inline && keyframes.has(name)) style.add("error", "E_css_animation", at, `the markup can't find @keyframes ${name}, only global ones`, `write @keyframes -global-${name}, and here still ${name}`);
      else style.add("error", "E_css_animation", at, `there is no @keyframes ${name} in this component`, nearest(name, style.inline ? keyframes : style.keyframes) && `did you mean ${nearest(name, style.inline ? keyframes : style.keyframes)}?`);
    }
  }
  for (const use of uses) if (use.class && !classes.has(use.class)) problems.push({ level: "warning", code: "W_class_without_rule", file: use.file, ...position(use.text, use.at), message: `no CSS rule uses the class '${use.class}'`, fix: nearest(use.class, classes) && `did you mean '${nearest(use.class, classes)}'?` });
}

/** Rewrites TypeScript's messages where it can't know the reason. */
function explainType({ file, line, column, code, message }, project) {
  const problem = { level: "error", code: "E_type", file, line, column, message: message.replace(/\s+/g, " ").slice(0, 280) };
  const name = /'"?([\w$:-]+)"?'/.exec(message)?.[1];
  const app = [...Object.keys(project.contract.data), ...Object.keys(project.contract.streams)], commands = Object.keys(project.contract.commands);
  if (/^TS(2304|2584|2552|2580|2591|2583)$/.test(code) && Object.hasOwn(GLOBAL_HINTS, name)) return { ...problem, code: "E_browser", message: `'${name}' doesn't exist here`, fix: GLOBAL_HINTS[name] };
  if ((code === "TS2307" || code === "TS2792") && outside(/'([^']+)'/.exec(message)[1], file)) return null; // already reported
  if (code === "TS2307" || code === "TS2792") return { ...problem, code: "E_import", message: `can't import '${/'([^']+)'/.exec(message)[1]}'`, fix: /'\./.test(message) ? "check the path. Components end in .svelte, helpers in .ts" : `available: ${Object.entries(MODULES).map(([m, what]) => `"${m}" (${what})`).join(", ")}` };
  const kind = /^Type '"([\w-]+)"' is not assignable to type '"checkbox" \| /.exec(message)?.[1];
  if (kind) return { ...problem, code: "E_attribute", message: `<input type="${kind}"> is not available`, fix: /date|time|month|week|color|file/.test(kind) ? "the system has no picker for it here. Use a text field, or build one from buttons" : "use <button>, or one of the types: text search number range checkbox radio password email tel url" };
  if (/^TS(2339|2551)$/.test(code) && / on type 'App'/.test(message)) return { ...problem, message: `the app has no '${name}'`, fix: nearest(name, [...app, ...commands]) ? `did you mean '${nearest(name, [...app, ...commands])}'?` : `data: ${app.join(", ")}. Commands: ${commands.join(", ")}` };
  if (/^TS(2339|2551)$/.test(code) && Object.hasOwn(MEMBER_HINTS, name) && /Element|Canvas|EventTarget/.test(message)) return { ...problem, code: "E_browser", message: `'.${name}' doesn't exist here`, fix: MEMBER_HINTS[name] };
  if (code === "TS2339" && /EventTarget/.test(message)) return { ...problem, fix: "use event.currentTarget, the element that has the handler" };
  if (name?.startsWith("on:")) return null; // already reported as old syntax
  if (code === "TS2353" && /type '(Common|Button|Input|TextArea|Select|Svg)/.test(message)) return { ...problem, code: "E_attribute", message: `'${name}' is not a supported attribute here`, fix: name === "contenteditable" ? "use <textarea>" : nearest(name, ATTRIBUTES) && `did you mean '${nearest(name, ATTRIBUTES)}'?` };
  if (code === "TS2540") return { ...problem, code: "E_app_data", message: `'${name}' belongs to the app and is read-only`, fix: `call one of its commands: ${commands.join(", ")}` };
  return problem;
}
const ATTRIBUTES = "onclick ondblclick oncontextmenu onpointerdown onpointermove onpointerup onpointerenter onpointerleave onmousedown onmousemove onmouseup onmouseenter onmouseleave onwheel onscroll onkeydown onkeyup onfocus onblur oninput onchange onsubmit class style id title tabindex hidden role disabled placeholder value type checked src alt href for viewBox".split(" ");

function tidy(problems) {
  const merged = new Map();
  for (const p of problems.sort((a, b) => a.file.localeCompare(b.file) || a.line - b.line || a.column - b.column)) {
    const key = `${p.file} ${p.code} ${p.message}`, first = merged.get(key);
    if (first) (first.also ??= []).push(p.line);
    else merged.set(key, p);
  }
  // A tag or attribute we refused ourselves makes TypeScript complain about the same spot.
  const ours = new Set([...merged.values()].filter((p) => p.code !== "E_type").map((p) => `${p.file}:${p.line}`));
  return [...merged.values()].filter((p) => !(p.code === "E_node_invalid_placement" && ours.has(`${p.file}:${p.line}`) && [...merged.values()].some((o) => o.code === "E_element" && o.file === p.file && o.line === p.line))).filter((p) => !(p.code === "E_type" && /svelteHTML|IntrinsicElements|not assignable to parameter of type 'keyof|No overload/.test(p.message) && ours.has(`${p.file}:${p.line}`)));
}

export function formatProblems(problems) {
  return problems.map((p) => {
    const also = p.also ? ` (also line${p.also.length > 1 ? "s" : ""} ${p.also.slice(0, 6).join(", ")}${p.also.length > 6 ? " ..." : ""})` : "";
    return `${p.level} ${p.code} ${p.file}:${p.line}:${p.column}${also}  ${p.message}${p.fix ? `\n    fix: ${p.fix}` : ""}`;
  }).join("\n");
}

function position(text, at) {
  const before = text.slice(0, at);
  return { line: before.split("\n").length, column: at - before.lastIndexOf("\n") };
}

function walk(node, visit) {
  if (!node || typeof node !== "object") return;
  if (Array.isArray(node)) return node.forEach((item) => walk(item, visit));
  if (typeof node.type === "string") visit(node);
  for (const key in node) if (key !== "parent" && key !== "metadata" && key !== "loc" && typeof node[key] === "object") walk(node[key], visit);
}

function findAll(node, type) {
  const found = [];
  walk(node, (n) => n.type === type && found.push(n));
  return found;
}
