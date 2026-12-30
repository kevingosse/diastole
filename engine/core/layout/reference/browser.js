// A hidden Chromium page for the reference tools. Everything here runs in Electron's main process.
const { app, BrowserWindow } = require('electron');
const fs = require('fs');
const path = require('path');

app.disableHardwareAcceleration();
app.commandLine.appendSwitch('force-device-scale-factor', process.env.SCALE || '1');
app.commandLine.appendSwitch('disable-renderer-backgrounding');

// Chromium insists on a profile folder. It can't be deleted while this process runs, so each run removes those of earlier ones.
const temp = process.env.LAYOUT_TEMP || app.getPath('temp');
const PROFILE = 'layout-reference-';
const running = (pid) => { try { process.kill(pid, 0); return true; } catch { return false; } };
for (const name of fs.readdirSync(temp)) if (name.startsWith(PROFILE) && !running(+name.slice(PROFILE.length))) fs.rmSync(path.join(temp, name), { recursive: true, force: true });
app.setPath('userData', path.join(temp, PROFILE + process.pid));

const open = async (width = 1200, height = 800, preferences = { webSecurity: false }) => {
  const win = new BrowserWindow({ width, height, show: false, useContentSize: true, skipTaskbar: true, webPreferences: { backgroundThrottling: false, ...preferences } });
  win.webContents.setAudioMuted(true);
  return win;
};

/** Calls `fn` (a function without outer references) inside the page with JSON arguments. */
const call = (win, fn, ...args) => win.webContents.executeJavaScript(`(${fn})(...${JSON.stringify(args).replace(/\u2028/g, '\\u2028').replace(/\u2029/g, '\\u2029')})`);

const openBase = async () => {
  const win = await open();
  await win.loadFile(path.join(__dirname, 'base.html'));
  await call(win, async () => { await document.fonts.load('16px Ahem'); await document.fonts.ready; });
  return win;
};

/** Lays out many trees: [{nodes, width, height}] to the per-node results of `measure`. */
const measureAll = async (win, cases) => {
  const out = [];
  for (let i = 0; i < cases.length; i += 200) out.push(...await call(win, (part) => part.map((c) => reference.measure(c.nodes, c.width, c.height)), cases.slice(i, i + 200)));
  return out;
};

const run = (main) => app.whenReady().then(main).then(() => app.exit(0), (e) => { console.error(e.stack || e); app.exit(1); });

module.exports = { open, openBase, call, measureAll, run, fs, path, app };
