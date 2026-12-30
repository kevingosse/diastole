// Turns the app author's TypeScript description (app.host.ts) into the contract used by every other part.
import { createHash } from "node:crypto";
import MagicString from "magic-string";
import { parse } from "./svelte.mjs";

export class ContractError extends Error {
  constructor(message, line) {
    super(line ? `line ${line}: ${message}` : message);
  }
}

const OPEN = '<script lang="ts">';

/** Reads app.host.ts. Returns the contract described in docs/architecture.md. */
export function readContract(source) {
  const { statements, lineOf, commentBefore } = parseTypeScript(source);
  const types = {}, interfaces = {};
  let app;
  for (const statement of statements) {
    const node = statement.type === "ExportNamedDeclaration" ? statement.declaration : statement;
    if (node?.type === "TSInterfaceDeclaration") {
      if (node.id.name === "App") app = node;
      else types[node.id.name] = interfaces[node.id.name] = node; // read below, because it may extend one that comes later
    } else if (node?.type === "TSTypeAliasDeclaration") {
      types[node.id.name] = typeOf(node.typeAnnotation, lineOf);
    } else {
      throw new ContractError("only interfaces and type aliases are allowed here", lineOf(statement));
    }
  }
  if (!app) throw new ContractError("there is no 'export interface App'");
  if (app.extends?.length) throw new ContractError("App can't extend anything, list its members", lineOf(app));
  for (const name in interfaces) types[name] = interfaceType(name, interfaces, lineOf);

  const data = {}, streams = {}, commands = {};
  for (const member of app.body.body) {
    const name = member.key?.name ?? member.key?.value;
    if (member.type === "TSMethodSignature") {
      commands[name] = command(member, lineOf);
    } else if (member.type === "TSPropertySignature") {
      const type = member.typeAnnotation?.typeAnnotation;
      if (!type) throw new ContractError(`${name} has no type`, lineOf(member));
      if (type.type === "TSTypeReference" && type.typeName.name === "Float32Array") streams[name] = { length: streamLength(name, commentBefore(member), lineOf(member)) };
      else if (type.type === "TSFunctionType") throw new ContractError(`${name}: write commands as methods, '${name}(...): void'`, lineOf(member));
      else data[name] = typeOf(type, lineOf);
    } else throw new ContractError("App may only have data members and methods", lineOf(member));
  }
  checkReferences({ types, data, commands });
  const body = { types, data, streams, commands };
  return { format: 1, hash: createHash("sha256").update(JSON.stringify(body)).digest("hex").slice(0, 16), ...body, source };
}

/** The declarations a UI sees when it imports "host". App data is read-only there. */
export function hostTypes(contract) {
  const { statements, offset } = parseTypeScript(contract.source);
  const text = new MagicString(contract.source);
  for (const statement of statements) {
    const node = statement.type === "ExportNamedDeclaration" ? statement.declaration : statement;
    if (statement === node) text.appendLeft(node.start - offset, "export ");
    walkProperties(node, (property) => {
      if (!property.readonly) text.appendLeft(property.start - offset, "readonly ");
    });
  }
  return `declare module "host" {\n${text.toString().trim()}\nexport const app: App;\n}\n`;
}

function parseTypeScript(source) {
  let program;
  try {
    program = parse(`${OPEN}${source}\n</script>`, { modern: true }).instance.content;
  } catch (error) {
    throw new ContractError(error.message.split("\n")[0], error.start?.line);
  }
  const lineOf = (node) => source.slice(0, node.start - OPEN.length).split("\n").length;
  const commentBefore = (node) => /\/\*\*((?:(?!\*\/)[\s\S])*)\*\/\s*$/.exec(source.slice(0, node.start - OPEN.length))?.[1] ?? "";
  return { statements: program.body, lineOf, commentBefore, offset: OPEN.length };
}

function walkProperties(node, visit) {
  if (!node || typeof node !== "object") return;
  if (Array.isArray(node)) return node.forEach((item) => walkProperties(item, visit));
  if (node.type === "TSPropertySignature") visit(node);
  for (const key in node) if (key !== "loc" && key !== "leadingComments") walkProperties(node[key], visit);
}

function streamLength(name, comment, line) {
  const length = Number(/@length\s+(\d+)/.exec(comment)?.[1] ?? /\d+/.exec(comment)?.[0]);
  if (!length) throw new ContractError(`${name}: say how many numbers the stream has, with '@length 48' in its comment`, line);
  return length;
}

function command(member, lineOf) {
  const parameters = member.parameters ?? member.params ?? [];
  const params = parameters.map((p) => {
    if (p.type !== "Identifier" || !p.typeAnnotation) throw new ContractError(`${member.key.name}: every parameter needs a name and a type`, lineOf(member));
    return { name: p.name, type: typeOf(p.typeAnnotation.typeAnnotation, lineOf), ...(p.optional && { optional: true }) };
  });
  const result = (member.typeAnnotation ?? member.returnType)?.typeAnnotation;
  if (!result || result.type === "TSVoidKeyword") return { params, returns: null };
  const inner = result.type === "TSTypeReference" && result.typeName.name === "Promise" && typeArguments(result)[0];
  if (!inner) throw new ContractError(`${member.key.name}: commands return void or Promise<...>`, lineOf(member));
  return { params, returns: inner.type === "TSVoidKeyword" ? { k: "null" } : typeOf(inner, lineOf) };
}

const typeArguments = (node) => (node.typeArguments ?? node.typeParameters)?.params ?? [];

/** With the fields of everything it extends. */
function interfaceType(name, interfaces, lineOf, inside = []) {
  const node = interfaces[name], fields = {}, optional = new Set();
  if (inside.includes(name)) throw new ContractError(`${name} extends itself`, lineOf(node));
  const parts = (node.extends ?? []).map(({ expression }) => {
    if (!Object.hasOwn(interfaces, expression.name)) throw new ContractError(`${name} can only extend other interfaces of this file`, lineOf(node));
    return interfaceType(expression.name, interfaces, lineOf, [...inside, name]);
  });
  for (const part of [...parts, objectType(node.body.body, lineOf)]) for (const field in part.fields) {
    fields[field] = part.fields[field];
    if (part.optional.includes(field)) optional.add(field);
    else optional.delete(field);
  }
  return { k: "object", fields, optional: [...optional] };
}

function objectType(members, lineOf) {
  const fields = {}, optional = [];
  for (const member of members) {
    if (member.type !== "TSPropertySignature" || !member.typeAnnotation) throw new ContractError("data types may only have plain fields", lineOf(member));
    const name = member.key.name ?? member.key.value;
    fields[name] = typeOf(member.typeAnnotation.typeAnnotation, lineOf);
    if (member.optional) optional.push(name);
  }
  return { k: "object", fields, optional };
}

function typeOf(node, lineOf) {
  switch (node.type) {
    case "TSStringKeyword": return { k: "string" };
    case "TSNumberKeyword": return { k: "number" };
    case "TSBooleanKeyword": return { k: "boolean" };
    case "TSNullKeyword": return { k: "null" };
    case "TSLiteralType": return { k: "literal", value: node.literal.type === "UnaryExpression" ? -node.literal.argument.value : node.literal.value };
    case "TSArrayType": return { k: "array", of: typeOf(node.elementType, lineOf) };
    case "TSParenthesizedType": return typeOf(node.typeAnnotation, lineOf);
    case "TSTypeOperator": return typeOf(node.typeAnnotation, lineOf);
    case "TSUnionType": return { k: "union", of: node.types.map((type) => typeOf(type, lineOf)) };
    case "TSTypeLiteral": return objectType(node.members, lineOf);
    case "TSTypeReference": {
      const name = node.typeName.name;
      const [first, second] = typeArguments(node);
      if (name === "Array" || name === "ReadonlyArray") return { k: "array", of: typeOf(first, lineOf) };
      if (name === "Record") return { k: "record", of: typeOf(second, lineOf) };
      return { k: "ref", name };
    }
    default: throw new ContractError(`this kind of type can't cross to the UI (${node.type.replace(/^TS|Keyword$/g, "")})`, lineOf(node));
  }
}

function checkReferences({ types, data, commands }) {
  const visit = (type, where) => {
    if (!type) return;
    if (type.k === "ref" && !types[type.name]) throw new ContractError(`${where}: unknown type '${type.name}'`);
    if (type.k === "object") for (const [field, inner] of Object.entries(type.fields)) visit(inner, `${where}.${field}`);
    if (Array.isArray(type.of)) type.of.forEach((inner) => visit(inner, where));
    else visit(type.of, where);
  };
  for (const [name, type] of Object.entries(types)) visit(type, name);
  for (const [name, type] of Object.entries(data)) visit(type, `App.${name}`);
  for (const [name, { params, returns }] of Object.entries(commands)) {
    params.forEach((p) => visit(p.type, `App.${name}(${p.name})`));
    visit(returns, `App.${name}`);
  }
}
