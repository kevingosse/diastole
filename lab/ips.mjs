// Prints the useful part of crash reports: node ips.mjs <since, ms> 
import fs from 'node:fs';
import path from 'node:path';
import os from 'node:os';
const folder = path.join(os.homedir(), 'Library/Logs/DiagnosticReports'), since = Number(process.argv[2] ?? 0);
if (fs.existsSync(folder)) for (const f of fs.readdirSync(folder).filter(f => f.endsWith('.ips') && /^(dia|com.apple.WebKit)/.test(f) && fs.statSync(path.join(folder, f)).mtimeMs >= since)) {
  const text = fs.readFileSync(path.join(folder, f), 'utf8'), at = text.indexOf('\n');
  let r; try { r = JSON.parse(text.slice(at + 1)); } catch (e) { console.log(f, 'unreadable'); continue; }
  const t = r.threads?.[r.faultingThread ?? 0];
  console.log(`-- ${f}: ${r.exception?.type} ${r.exception?.signal} ${r.exception?.subtype ?? ''} ${r.termination?.indicator ?? ''} ${JSON.stringify(r.asi ?? '').slice(0, 300)}`);
  for (const x of (r.lastExceptionBacktrace ?? t?.frames ?? []).slice(0, 22)) console.log('   ', r.usedImages?.[x.imageIndex]?.name ?? '?', x.symbol ?? '0x' + x.imageOffset?.toString(16), x.sourceFile ? `${x.sourceFile}:${x.sourceLine}` : '');
}
