// Which names does a script use without declaring them?
import { parse } from "acorn";

const FUNCTION = /^(FunctionDeclaration|FunctionExpression|ArrowFunctionExpression)$/, CLASS = /^Class(Declaration|Expression)$/;
const parts = (node) => Object.entries(node).flatMap(([key, value]) => (key !== "type" && value && typeof value === "object" ? value : [])).filter((n) => n?.type);

/** The names a pattern declares, and the expressions in it. */
function pattern(node, names, inside) {
  switch (node?.type) {
    case "Identifier": names.add(node.name); break;
    case "ObjectPattern": for (const p of node.properties) { if (p.computed) inside.push(p.key); pattern(p.argument ?? p.value, names, inside); } break;
    case "ArrayPattern": for (const p of node.elements) pattern(p, names, inside); break;
    case "AssignmentPattern": inside.push(node.right); pattern(node.left, names, inside); break;
    case "RestElement": pattern(node.argument, names, inside); break;
  }
}

/** Everything declared in a function's body. Blocks are treated like the function around them, which is good enough here. */
function declared(node, names) {
  if (node.type === "VariableDeclaration") for (const d of node.declarations) pattern(d.id, names, []);
  if (node.type === "FunctionDeclaration" || node.type === "ClassDeclaration") names.add(node.id.name);
  if (!FUNCTION.test(node.type) && !CLASS.test(node.type)) for (const part of parts(node)) declared(part, names);
}

export function unknownNames(code) {
  const found = new Set();
  const visit = (node, scopes) => {
    if (node.type === "Identifier") { if (!scopes.some((s) => s.has(node.name))) found.add(node.name); return; }
    if (FUNCTION.test(node.type)) {
      const names = new Set(["arguments", node.id?.name]), inside = [];
      for (const p of node.params) pattern(p, names, inside);
      for (const part of parts(node.body)) declared(part, names);
      if (node.body.type === "BlockStatement") for (const s of node.body.body) declared(s, names);
      for (const part of [...inside, node.body]) visit(part, [names, ...scopes]);
      return;
    }
    if (node.type === "CatchClause") { const names = new Set(); pattern(node.param, names, []); visit(node.body, [names, ...scopes]); return; }
    if (CLASS.test(node.type) && node.id) scopes = [new Set([node.id.name]), ...scopes];
    const unused = new Set([/^(MemberExpression)$/.test(node.type) && !node.computed && node.property,
      /^(Property|MethodDefinition|PropertyDefinition)$/.test(node.type) && !node.computed && node.key, CLASS.test(node.type) && node.id, node.label]);
    for (const part of parts(node)) if (!unused.has(part)) visit(part, scopes);
  };
  const program = parse(code, { ecmaVersion: 2023 }), top = new Set();
  for (const s of program.body) { declared(s, top); }
  visit(program, [top]);
  return [...found].sort();
}
