// Svelte refuses some directives when it doesn't compile for a browser. This rewrites them into attributes with a function
// as value, which kit/engine/tree.js understands. Transitions and animations then run Svelte's own code.
//
//   transition:fly={{ y: 8 }}     dia-transition:both={() => [fly, { y: 8 }]}
//   animate:flip                  dia-animate={() => [flip, undefined]}
//   bind:value={text}             dia-bind:value={() => [() => text, (v) => { text = v; }]}
//   bind:checked={on}             checked={on} dia-bind:checked={(v) => { on = v; }}
//   <select bind:value={id}>      <select dia-select={() => [() => id, (v) => { id = v; }]}>
//   <option value={id}>           <option dia-value={() => id}>, because Svelte would turn null and undefined into nothing
//   <svelte:window onkeydown>     <dia-window onkeydown>

const isText = ({ value }) => value === true || (Array.isArray(value) && value.every((part) => part.type === "Text"));

/** `indeterminate` is a property. In a template, browsers would ignore it. */
export function setProperties(text, tree) {
  (function visit(node) {
    if (!node || typeof node !== "object") return;
    if (Array.isArray(node)) return node.forEach(visit);
    if (node.type === "RegularElement") for (const a of node.attributes) if (a.type === "Attribute" && a.name === "indeterminate" && isText(a)) text.overwrite(a.start, a.end, "indeterminate={true}");
    for (const key in node) if (key !== "parent" && key !== "metadata" && key !== "loc") visit(node[key]);
  })(tree.fragment);
}

/** @param {import("magic-string").default} text the component's source @param {object} tree its syntax tree */
export function rewriteDirectives(text, tree) {
  const source = text.original, code = (node) => source.slice(node.start, node.end);
  visit(tree.fragment);

  function visit(node) {
    if (!node || typeof node !== "object") return;
    if (Array.isArray(node)) return node.forEach(visit);
    if (node.type === "SvelteWindow") {
      text.overwrite(node.start, node.start + "<svelte:window".length, "<dia-window");
      const close = source.lastIndexOf("</svelte:window", node.end);
      if (close > node.start) text.overwrite(close, close + "</svelte:window".length, "</dia-window");
    }
    // `bind:` between components works as it is.
    if (/^(RegularElement|SvelteElement|SvelteWindow)$/.test(node.type)) for (const attribute of node.attributes) directive(attribute, node);
    for (const key in node) if (key !== "parent" && key !== "metadata" && key !== "loc") visit(node[key]);
  }

  function directive(d, element) {
    if (d.type === "TransitionDirective") {
      const kind = d.intro && d.outro ? "both" : d.intro ? "in" : "out";
      text.overwrite(d.start, d.end, `dia-transition:${kind}${d.modifiers.includes("global") ? ":global" : ""}={() => [${d.name}, ${d.expression ? code(d.expression) : "undefined"}]}`);
    } else if (d.type === "AnimateDirective") {
      text.overwrite(d.start, d.end, `dia-animate={() => [${d.name}, ${d.expression ? code(d.expression) : "undefined"}]}`);
    } else if (d.type === "BindDirective" && d.name !== "this") text.overwrite(d.start, d.end, binding(d, element));
    else if (d.type === "Attribute" && d.name === "value" && /^(select|option)$/.test(element.name) && !isText(d)) {
      text.overwrite(d.start, d.end, element.name === "select" ? `dia-select={() => [() => ${attributeValue(d)}]}` : `dia-value={() => ${attributeValue(d)}}`);
    }
  }

  function binding({ name, expression }, element) {
    // bind:value={() => get(), (v) => set(v)}
    const pair = expression.type === "SequenceExpression" ? expression.expressions.map(code) : null;
    const get = pair ? `(${pair[0]})()` : code(expression), set = (value) => (pair ? `(${pair[1]})(${value})` : `${code(expression)} = ${value}`);
    if (name === "group") {
      const own = element.attributes.find((a) => a.name === "value"), value = own ? attributeValue(own) : "undefined";
      if (inputType(element) === "radio") return `checked={${get} === ${value}} dia-bind:checked={(on) => { if (on) ${set(value)}; }}`;
      return `checked={${get}.includes(${value})} dia-bind:checked={(on) => { ${set(`on ? [...${get}, ${value}] : ${get}.filter((v) => v !== ${value})`)}; }}`;
    }
    if (name === "value") return `${element.name === "select" ? "dia-select" : "dia-bind:value"}={() => [() => ${get}, (v) => { ${set("v")}; }]}`;
    const callback = `dia-bind:${name}={(v) => { ${set("v")}; }}`;
    if (/^scroll/.test(name)) return `dia-set:${name}={${get}} ${callback}`;
    return /^(checked|indeterminate)$/.test(name) ? `${name}={${get}} ${callback}` : callback; // sizes are only reported
  }
  function attributeValue({ value }) {
    if (value === true) return "true";
    const parts = Array.isArray(value) ? value : [value];
    return parts.length === 1 ? (parts[0].type === "Text" ? JSON.stringify(parts[0].data) : code(parts[0].expression)) : `\`${parts.map((p) => (p.type === "Text" ? p.data.replace(/[`$\\]/g, "\\$&") : `\${${code(p.expression)}}`)).join("")}\``;
  }
  function inputType(element) {
    const type = element.attributes.find((a) => a.name === "type");
    return type && attributeValue(type).replaceAll('"', "");
  }
}
