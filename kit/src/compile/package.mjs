// The .dia file: "DIA1", header length, JSON header, then every file's bytes. See docs/architecture.md.
import { createHash } from "node:crypto";

const MAGIC = Buffer.from("DIA1");
export const TYPES = { html: "text/html", js: "text/javascript", css: "text/css", json: "application/json", svg: "image/svg+xml", png: "image/png", jpg: "image/jpeg", webp: "image/webp", woff2: "font/woff2" };
const typeOf = (name) => TYPES[name.split(".").at(-1)] ?? "text/plain";

/** @param {{ path: string, bytes: Uint8Array | string }[]} files */
export function writePackage(header, files) {
  const bodies = files.map(({ bytes }) => Buffer.from(bytes));
  const json = Buffer.from(JSON.stringify({ format: 1, ...header, files: files.map(({ path }, i) => ({ path, size: bodies[i].length, type: typeOf(path) })) }));
  const length = Buffer.alloc(4);
  length.writeUInt32LE(json.length);
  const bytes = Buffer.concat([MAGIC, length, json, ...bodies]);
  return { bytes, id: createHash("sha256").update(bytes).digest("hex").slice(0, 12) };
}

export function readPackage(bytes) {
  if (!bytes.subarray(0, 4).equals(MAGIC)) throw new Error("not a Diastole package");
  const length = bytes.readUInt32LE(4), header = JSON.parse(bytes.subarray(8, 8 + length).toString());
  const files = new Map();
  let at = 8 + length;
  for (const { path, size } of header.files) {
    files.set(path, bytes.subarray(at, at + size));
    at += size;
  }
  return { header, files };
}
