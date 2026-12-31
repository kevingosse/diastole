// What the tests need from the system they run on.
import { spawnSync } from 'node:child_process';
import os from 'node:os';
import path from 'node:path';

export const windows = process.platform === 'win32', mac = process.platform === 'darwin';

const folder = windows ? process.env.LOCALAPPDATA : mac ? path.join(os.homedir(), 'Library/Application Support') : path.join(os.homedir(), '.local/share');
export const running = path.join(folder, 'Diastole', 'running');  // the announcements of all apps

export const program = (bin, name) => path.join(bin, windows ? name + '.exe' : name);

// Outside of Windows, nobody can click for a program from the outside without asking the user first. There, a library in the
// demo app and in the preview does it: native/poke_mac.mm.
export const pokes = bin => mac ? { ...process.env, DYLD_INSERT_LIBRARIES: path.join(bin, 'libdia-poke.dylib') } : process.env;

const lines = (command, ...args) => (spawnSync(command, args, { encoding: 'utf8', maxBuffer: 1 << 26 }).stdout ?? '').split(/\r?\n/).filter(Boolean);
// WebKit's processes on macOS don't say whose they are.
const pages = () => mac ? lines('ps', '-axo', 'pid=,comm=').filter(l => l.includes('com.apple.WebKit.WebContent')) : [];
const before = new Set(pages());

// The processes that the tests with this folder left behind.
export function leftBehind(folder) {
  const mark = path.basename(folder);
  if (windows) return lines('powershell', '-NoProfile', '-Command',
    `(Get-CimInstance Win32_Process | Where-Object { $_.Name -match '^(msedgewebview2|diastole-|dia-)' -and $_.CommandLine -like '*${mark}*' }).ProcessId`);
  return [...lines('ps', '-axo', 'pid=,command=').filter(l => l.includes(mark) && !l.includes('run.mjs')), ...pages().filter(l => !before.has(l))];
}
