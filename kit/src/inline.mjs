// Styles that stand in the markup: style="width: {w}px", style={open ? "color: red" : ""}, style:width="{w}px".

/** Takes the place of an expression in a style: a letter for CSS, and one that nobody writes. */
export const HOLE = "\uFDD0";

/**
 * The texts that `node` can become, as far as they stand in the source.
 * @param node an expression, or the value of an attribute
 * @returns {{ start: number, end: number, holes: { start: number, end: number, inner: object }[] }[]} `holes`: where the expressions in it are
 */
export function texts(node) {
  if (Array.isArray(node)) return [{ start: node[0].start, end: node.at(-1).end, holes: node.filter((part) => part.type === "ExpressionTag").map(({ start, end, expression }) => ({ start, end, inner: expression })) }];
  switch (node?.type) {
    case "ExpressionTag": case "TSAsExpression": case "TSSatisfiesExpression": case "TSNonNullExpression": return texts(node.expression);
    case "ConditionalExpression": return [...texts(node.consequent), ...texts(node.alternate)];
    case "LogicalExpression": return [...(node.operator === "&&" ? [] : texts(node.left)), ...texts(node.right)];
    case "TemplateLiteral": return [{ start: node.start + 1, end: node.end - 1, holes: node.expressions.map((inner, i) => ({ start: node.quasis[i].end, end: node.quasis[i + 1].start, inner })) }];
    case "Literal":
      if (typeof node.value === "string") return [{ start: node.start + 1, end: node.end - 1, holes: [] }];
      if (typeof node.value === "number") return [{ start: node.start, end: node.end, holes: [] }];
  }
  return [];
}

/** Every string in an expression, wherever it is: `[a && "color: red", b].join(";")`. */
export function strings(node) {
  if (!node || typeof node !== "object") return [];
  if (Array.isArray(node)) return node.flatMap(strings);
  if (node.type === "TemplateLiteral" || (node.type === "Literal" && typeof node.value === "string")) return texts(node);
  return Object.entries(node).filter(([key]) => !/^(parent|metadata|loc|start|end)$/.test(key)).flatMap(([, value]) => strings(value)).sort((a, b) => a.start - b.start);
}
