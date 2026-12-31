/** The candidate that is at most two typing mistakes away from `word`, if any. */
export function nearest(word, candidates) {
  let best, limit = Math.min(3, Math.ceil(word.length / 2));
  for (const candidate of candidates) {
    if (Math.abs(candidate.length - word.length) >= limit) continue;
    const d = distance(word, candidate);
    if (d < limit) { limit = d; best = candidate; }
  }
  return best;
}

/** How many letters are missing, too many, wrong, or swapped with the next one. */
function distance(a, b) {
  let before = [], last = [], row = Array.from({ length: b.length + 1 }, (_, i) => i);
  for (let i = 1; i <= a.length; i++) {
    [before, last, row] = [last, row, [i]];
    for (let j = 1; j <= b.length; j++) {
      row[j] = Math.min(last[j] + 1, row[j - 1] + 1, last[j - 1] + (a[i - 1] === b[j - 1] ? 0 : 1));
      if (i > 1 && j > 1 && a[i - 1] === b[j - 2] && a[i - 2] === b[j - 1]) row[j] = Math.min(row[j], before[j - 2] + 1);
    }
  }
  return row[b.length];
}
