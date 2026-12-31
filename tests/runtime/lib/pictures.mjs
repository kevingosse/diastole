// Compares what both backends draw.
import fs from 'node:fs';
import { decode } from '../../../kit/src/preview/png.mjs';

const kSize = 8;

// The mean colour of every 8 x 8 pixels. Edges may differ by a shade, letters by the kind of smoothing.
export function blocks(file, part) {
  const { width, height, data } = decode(fs.readFileSync(file)), [left, top, across, down] = part ?? [0, 0, width, height], w = Math.floor(across / kSize), h = Math.floor(down / kSize), mean = [];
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
