// Just enough PNG to put frames side by side in one picture.
import zlib from "node:zlib";

export function decode(png) {
  let at = 8, width, height, channels;
  const data = [];
  while (at < png.length) {
    const length = png.readUInt32BE(at), type = png.toString("latin1", at + 4, at + 8), body = png.subarray(at + 8, at + 8 + length);
    if (type === "IHDR") { width = body.readUInt32BE(0); height = body.readUInt32BE(4); channels = { 2: 3, 6: 4 }[body[9]]; if (body[8] !== 8 || !channels || body[12]) throw new Error("unexpected PNG format"); }
    if (type === "IDAT") data.push(body);
    at += 12 + length;
  }
  const raw = zlib.inflateSync(Buffer.concat(data)), stride = width * channels, out = Buffer.alloc(width * height * 4, 255);
  const line = Buffer.alloc(stride), above = Buffer.alloc(stride);
  for (let y = 0; y < height; y++) {
    const filter = raw[y * (stride + 1)], from = y * (stride + 1) + 1;
    for (let i = 0; i < stride; i++) {
      const a = i >= channels ? line[i - channels] : 0, b = above[i], c = i >= channels ? above[i - channels] : 0;
      line[i] = raw[from + i] + (filter === 1 ? a : filter === 2 ? b : filter === 3 ? (a + b) >> 1 : filter === 4 ? paeth(a, b, c) : 0);
    }
    for (let x = 0; x < width; x++) line.copy(out, (y * width + x) * 4, x * channels, x * channels + channels);
    line.copy(above);
  }
  return { width, height, data: out };
}
function paeth(a, b, c) {
  const p = a + b - c, pa = Math.abs(p - a), pb = Math.abs(p - b), pc = Math.abs(p - c);
  return pa <= pb && pa <= pc ? a : pb <= pc ? b : c;
}

export function encode({ width, height, data }) {
  const raw = Buffer.alloc(height * (width * 4 + 1));
  for (let y = 0; y < height; y++) data.copy(raw, y * (width * 4 + 1) + 1, y * width * 4, (y + 1) * width * 4);
  const head = Buffer.alloc(13);
  head.writeUInt32BE(width, 0); head.writeUInt32BE(height, 4); head[8] = 8; head[9] = 6;
  return Buffer.concat([Buffer.from([137, 80, 78, 71, 13, 10, 26, 10]), chunk("IHDR", head), chunk("IDAT", zlib.deflateSync(raw, { level: 4 })), chunk("IEND", Buffer.alloc(0))]);
}
function chunk(type, body) {
  const out = Buffer.alloc(12 + body.length);
  out.writeUInt32BE(body.length, 0); out.write(type, 4, "latin1"); body.copy(out, 8);
  out.writeUInt32BE(zlib.crc32(out.subarray(4, 8 + body.length)), 8 + body.length);
  return out;
}

/** Puts frames in a grid, scaled to fit `maxWidth`, each with its caption. */
export function contactSheet(frames, captions, maxWidth = 1800) {
  const columns = frames.length <= 3 ? frames.length : frames.length === 4 ? 2 : frames.length <= 9 ? 3 : 4, gap = 6, bar = 22;
  const scale = Math.min(1, (maxWidth - gap * (columns - 1)) / columns / frames[0].width);
  const w = Math.round(frames[0].width * scale), h = Math.round(frames[0].height * scale), rows = Math.ceil(frames.length / columns);
  const sheet = { width: columns * w + (columns - 1) * gap, height: rows * (h + bar) + (rows - 1) * gap, data: null };
  sheet.data = Buffer.alloc(sheet.width * sheet.height * 4);
  for (let i = 3; i < sheet.data.length; i += 4) sheet.data[i] = 255;
  frames.forEach((frame, i) => {
    const left = (i % columns) * (w + gap), top = Math.floor(i / columns) * (h + bar + gap);
    caption(sheet, left + 6, top + 4, captions[i]);
    shrink(frame, sheet, left, top + bar, w, h);
  });
  return sheet;
}

function shrink(from, to, left, top, w, h) {
  const sx = from.width / w, sy = from.height / h;
  for (let y = 0; y < h; y++) for (let x = 0; x < w; x++) {
    const x0 = Math.floor(x * sx), x1 = Math.max(x0 + 1, Math.min(from.width, Math.round((x + 1) * sx))), y0 = Math.floor(y * sy), y1 = Math.max(y0 + 1, Math.min(from.height, Math.round((y + 1) * sy)));
    let r = 0, g = 0, b = 0, n = 0;
    for (let v = y0; v < y1; v++) for (let u = x0; u < x1; u++) { const p = (v * from.width + u) * 4; r += from.data[p]; g += from.data[p + 1]; b += from.data[p + 2]; n++; }
    const q = ((top + y) * to.width + left + x) * 4;
    to.data[q] = r / n; to.data[q + 1] = g / n; to.data[q + 2] = b / n;
  }
}

// 5 x 7 dots per character, one number per row.
const FONT = { 0: "14 17 19 21 25 17 14", 1: "4 12 4 4 4 4 14", 2: "14 17 1 2 4 8 31", 3: "31 2 4 2 1 17 14", 4: "2 6 10 18 31 2 2", 5: "31 16 30 1 1 17 14", 6: "6 8 16 30 17 17 14", 7: "31 1 2 4 8 8 8", 8: "14 17 17 14 17 17 14", 9: "14 17 17 15 1 2 12", m: "0 0 26 21 21 21 21", s: "0 0 15 16 14 1 30", " ": "0 0 0 0 0 0 0", ".": "0 0 0 0 0 12 12" };
function caption(sheet, left, top, text, size = 2) {
  const dot = (x, y) => { const p = (y * sheet.width + x) * 4; if (x < sheet.width) sheet.data[p] = sheet.data[p + 1] = sheet.data[p + 2] = 255; };
  [...text].forEach((c, i) => (FONT[c] ?? FONT[" "]).split(" ").forEach((row, y) => {
    for (let x = 0; x < 5; x++) if (Number(row) & (16 >> x)) for (let v = 0; v < size; v++) for (let u = 0; u < size; u++) dot(left + (i * 6 + x) * size + u, top + y * size + v);
  }));
}
