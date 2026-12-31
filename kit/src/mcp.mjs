// The same commands as an MCP server on standard input and output, for agents that live inside an app.
import path from "node:path";
import readline from "node:readline";
import * as commands from "./commands.mjs";

const folder = { type: "string", description: "The UI's folder, with its App.svelte" };
const app = { type: "string", description: "Which running app, when there are several" };
const actions = { type: "string", description: 'Done in order before looking: click ".play"; type ".search" blue; hover ".card"; key Escape; drag ".seek" 0.7; hold ".card" ".lane" (a drag that doesn\'t let go); drop; scroll ".list" 400; wait 300; set playing false. A target is a selector, or a text or label in quotes: an exact one wins, else the first that contains it. Then everything comes to rest first, for up to 1 s, unless a wait is the last action' };
const size = { type: "array", items: { type: "number" }, minItems: 2, maxItems: 2, description: "Window size, [width, height]" };
const looks = { dark: { type: "boolean", description: "As if the user had chosen dark in the system" }, light: { type: "boolean" }, "reduced-motion": { type: "boolean" } };
const settle = { type: "number", description: "ms before the first action (1500). 0 shows the opening animation" };

const TOOLS = {
  guide: ["Read this first: how to write a UI for the app, and the data and commands it offers", { folder }],
  pull: ["Get the running app's types, current data, and the sources of its UI, into the folder", { folder, app, sources: { type: "boolean", description: "Overwrite sources that differ" } }],
  check: ["Find every mistake in the UI, with fixes", { folder }],
  shot: ["Draw the UI to a picture, after some actions if you like. Several times in `at` give a film strip, to judge motion", { folder, do: actions, at: { type: "array", items: { type: "number" }, description: "ms after the last action, one frame each" }, size, settle, clip: { type: "string", description: "Only this element" }, ...looks }],
  explain: ["Say why an element has its size, place, visibility and styles, with source lines", { folder, selector: { type: "string" }, do: actions, size, settle, ...looks }, ["selector"]],
  push: ["Put the UI in the running app. It's kept only if it really works there", { folder, app }],
  rollback: ["Bring back the app's previous UI", { app }],
  reset: ["Bring back the app's built-in UI", { app }],
  live: ["A picture of the running app", { app }],
  log: ["What the running UI logged", { app }],
  perf: ["Frame rate, CPU and memory of the running UI", { app, seconds: { type: "number" } }],
};

export function serve() {
  readline.createInterface({ input: process.stdin }).on("line", async (line) => {
    const { id, method, params } = JSON.parse(line);
    if (id === undefined) return; // a notification
    const send = (body) => process.stdout.write(`${JSON.stringify({ jsonrpc: "2.0", id, ...body })}\n`);
    switch (method) {
      case "initialize": return send({ result: { protocolVersion: params.protocolVersion, capabilities: { tools: {} }, serverInfo: { name: "diastole", version: "0.1.0" }, instructions: "Call `guide` before writing a UI." } });
      case "ping": return send({ result: {} });
      case "tools/list": return send({ result: { tools: Object.entries(TOOLS).map(([name, [description, properties, required = []]]) => ({ name, description, inputSchema: { type: "object", properties, required } })) } });
      case "tools/call": return send({ result: await call(params.name, params.arguments ?? {}) });
      default: return send({ error: { code: -32601, message: `unknown method ${method}` } });
    }
  });
}

async function call(name, options) {
  if (!Object.hasOwn(TOOLS, name)) return { isError: true, content: [{ type: "text", text: `there is no tool called ${name}` }] };
  try {
    const { ok, text, image } = await commands[name]({ ...options, folder: path.resolve(options.folder ?? ".") });
    const content = [{ type: "text", text: text || "done" }];
    if (image) content.push({ type: "image", mimeType: "image/png", data: image.toString("base64") });
    return { isError: !ok, content };
  } catch (error) {
    return { isError: true, content: [{ type: "text", text: error.message }] };
  }
}
