// Compares what both backends draw.
import fs from 'node:fs';
import { isMainThread, parentPort, Worker, workerData } from 'node:worker_threads';
import { decode } from '../../../kit/src/preview/png.mjs';

const kSize = 8;

// The mean colour of every 8 x 8 pixels. Edges may differ by a shade, letters by the kind of smoothing. `parts`: a list of
// [left, top, width, height], then the result is a list, too. Reading a picture takes a while, in which no other test could
// go on. So that happens in a thread of its own.
export const blocks = (file, parts) => new Promise((done, fail) => new Worker(new URL(import.meta.url), { workerData: { file, parts } }).on('message', done).on('error', fail));
// The parts of a page whose cells have this size in CSS px.
export const cells = (count, columns, width, height, scale) => Array.from({ length: count }, (_, i) => [i % columns * width, Math.floor(i / columns) * height, width, height].map(v => Math.round(v * scale)));

if (!isMainThread && workerData?.file) {
  const picture = decode(fs.readFileSync(workerData.file));
  parentPort.postMessage(workerData.parts ? workerData.parts.map(part => means(picture, part)) : means(picture, [0, 0, picture.width, picture.height]));
}

function means({ width, data }, [left, top, across, down]) {
  const w = Math.floor(across / kSize), h = Math.floor(down / kSize), mean = [];
  for (let y = 0; y < h; y++) for (let x = 0; x < w; x++) {
    const sum = [0, 0, 0];
    for (let v = 0; v < kSize; v++) for (let u = 0; u < kSize; u++) for (let c = 0; c < 3; c++) sum[c] += data[4 * ((top + y * kSize + v) * width + left + x * kSize + u) + c];
    mean.push(sum.map(s => s / kSize / kSize));
  }
  return { w, h, mean };
}

// How far apart the most different blocks are, of 255, and where that is.
export function difference(one, other) {
  let most = one.w === other.w && one.h === other.h ? 0 : 255, at = [0, 0];
  if (!most) one.mean.forEach((mean, k) => mean.forEach((v, c) => {
    const off = Math.abs(v - other.mean[k][c]);
    if (off > most) { most = off; at = [(k % one.w) * kSize, Math.floor(k / one.w) * kSize]; }
  }));
  return { most, at };
}
