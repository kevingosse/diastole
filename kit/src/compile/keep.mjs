// Rewrites `$state` so that its values survive when the UI is replaced.
//
//   let open = $state(false);   becomes   let open = $state(__keep.value("open", () => (false)));
//
// plus one line that tells the runtime how to read the values back. web/keep.svelte.js has the other half.
import MagicString from "magic-string";
import { parse } from "../svelte.mjs";

/** @param {MagicString} text a component's source @param {object} tree its syntax tree */
export function keepComponentState(text, tree, file) {
  rewrite(text, tree.module?.content, `keepModule(${JSON.stringify(`${file}:module`)})`);
  rewrite(text, tree.instance?.content, `keepComponent(${JSON.stringify(file)})`);
}

/** For .svelte.ts files. @returns {string} */
export function keepModuleState(source, file) {
  const open = '<script lang="ts">';
  const text = new MagicString(source, { filename: file });
  rewrite(text, parse(`${open}${source}\n</script>`, { modern: true }).instance.content, `keepModule(${JSON.stringify(file)})`, open.length);
  return text.toString();
}

function rewrite(text, program, keeper, offset = 0) {
  if (!program) return;
  const names = [];
  for (const statement of program.body) {
    const declaration = statement.type === "ExportNamedDeclaration" ? statement.declaration : statement;
    if (declaration?.type !== "VariableDeclaration") continue;
    for (const { id, init } of declaration.declarations) {
      const raw = isRune(init, "raw");
      if (id.type !== "Identifier" || !(raw || isRune(init))) continue;
      const [initial] = init.arguments, name = JSON.stringify(id.name);
      if (initial) {
        text.appendLeft(initial.start - offset, `__keep.value(${name}, () => (`);
        text.appendRight(initial.end - offset, "))");
      } else text.appendLeft(init.end - 1 - offset, `__keep.value(${name}, () => undefined)`);
      names.push(`${name}: () => ${raw ? id.name : `$state.snapshot(${id.name})`}`);
    }
  }
  if (!names.length && !keeper.startsWith("keepComponent")) return;
  // On the same line as what was there before, so that line numbers in messages stay right.
  text.appendLeft(program.start - offset + (offset ? offset : 0), `import { ${keeper.split("(")[0]} } from "dia:keep"; const __keep = ${keeper};`);
  if (names.length) text.appendRight(program.end - offset, `\n;__keep.track({ ${names.join(", ")} });`);
}

function isRune(node, member) {
  if (node?.type !== "CallExpression") return false;
  const { callee } = node;
  if (!member) return callee.type === "Identifier" && callee.name === "$state";
  return callee.type === "MemberExpression" && callee.object.name === "$state" && callee.property.name === member;
}
