// Asks Chromium which declarations make it stop drawing a control in its own way. Writes looks.json:
//
//   electron capture_looks.js
//
//   { "css": "...", "kinds": [[tag, type], ...], "declarations": ["...", ...], "native": ["110...", ...] }
//
// `native` has one row per kind, and in it a 1 for each declaration with which Chromium still draws the control itself.
//
// No script can ask for that, so the pixels tell: each control is drawn twice, once with `appearance: none`. When both look
// the same, Chromium has given up its own look.
const { app, BrowserWindow, nativeTheme } = require('electron');
const fs = require('fs'), path = require('path');

const KINDS = [['button', ''], ...['button', 'submit', 'reset', 'text', 'search', 'number', 'password', 'date', 'color', 'checkbox', 'radio', 'range'].map((t) => ['input', t]), ['textarea', ''], ['select', '']];
const CSS = '@keyframes tint { from, to { background-color: #fcc } } @keyframes edge { from, to { border-top-color: red } }';
const DECLARATIONS = ['', 'appearance: auto',
  'background-color: #fcc', 'background-image: linear-gradient(#fcc, #fcc)', 'background-position: 1px 1px', 'background-position-x: 1px', 'background-size: 10px', 'background-repeat: no-repeat',
  'background-clip: padding-box', 'background-origin: content-box', 'background-attachment: fixed', 'background-blend-mode: multiply', 'background: none', 'background: #fcc',
  'border-top-color: red', 'border-left-style: solid', 'border-bottom-width: 3px', 'border-color: red', 'border: 2px outset buttonborder', 'border: 0', 'border-inline-color: red', 'border-block-width: 2px',
  'border-image-source: none', 'border-image: none', 'border-image-width: 1', 'border-spacing: 1px',
  'border-top-left-radius: 4px', 'border-radius: 8px', 'border-end-end-radius: 4px', 'border-radius: 0',
  'color: red', 'box-shadow: 0 0 2px red', 'outline: 1px solid red', 'padding: 8px', 'accent-color: red', 'filter: brightness(.9)', 'opacity: .5', 'color-scheme: dark', 'box-sizing: content-box', 'mask-image: linear-gradient(#000, #000)',
  'background-color: revert', 'background-color: unset', 'background-color: initial', 'background-color: inherit', 'background-color: revert-layer', 'background-color: var(--nothing)', 'background-color: nonsense',
  'border-color: revert', 'border-color: unset', 'border-radius: revert', 'border-radius: unset', 'all: revert', 'all: unset',
  'animation: tint 1s 1s both paused', 'animation: edge 1s 1s both paused'];
// Far enough apart for padding, shadows and `content-box`.
const W = 40, H = 24, STEP_X = 80, STEP_Y = 60, COLUMNS = 20;

app.disableHardwareAcceleration();
app.commandLine.appendSwitch('force-device-scale-factor', '1');
app.whenReady().then(async () => {
  nativeTheme.themeSource = 'light';
  try {
    const cases = KINDS.flatMap((k) => DECLARATIONS.map((d) => [k, d]));
    const place = (i) => [(i % COLUMNS) * STEP_X + 6, Math.floor(i / COLUMNS) * STEP_Y + 6];
    const one = ([[tag, type], d], i, more) => {
      const [x, y] = place(i);
      return `<${tag} ${type ? `type="${type}"` : ''} style="${d}; position: absolute; left: ${x}px; top: ${y}px; width: ${W}px; height: ${H}px; margin: 0; ${more}">${tag === 'input' ? '' : `</${tag}>`}`;
    };
    const html = '<!doctype html><style>body { margin: 0; background: #0a8 }' + CSS + '</style>'
      + cases.map((c, i) => one(c, i * 2, '') + one(c, i * 2 + 1, 'appearance: none')).join('');
    const height = Math.ceil((cases.length * 2) / COLUMNS) * STEP_Y;
    const win = new BrowserWindow({ show: false, width: COLUMNS * STEP_X, height, useContentSize: true, webPreferences: { offscreen: true, backgroundThrottling: false } });
    win.setContentSize(COLUMNS * STEP_X, height);
    const file = path.join(app.getPath('temp'), `looks${process.pid}.html`);
    fs.writeFileSync(file, html);
    await win.loadFile(file);
    fs.unlinkSync(file);
    await new Promise((r) => setTimeout(r, 1000));
    const image = await win.webContents.capturePage(), { width } = image.getSize(), pixels = image.toBitmap();
    if (image.getSize().height < height) throw new Error('the picture is too small');
    const same = (i) => {
      const [ax, ay] = place(i * 2), [bx, by] = place(i * 2 + 1);
      // The left edge is enough: on the right a <select> keeps its arrow even when it's styled.
      for (let y = -3; y < H + 3; y++) for (let x = -3; x < 12; x++) {
        const p = ((ay + y) * width + ax + x) * 4, q = ((by + y) * width + bx + x) * 4;
        for (let c = 0; c < 3; c++) if (Math.abs(pixels[p + c] - pixels[q + c]) > 2) return false;
      }
      return true;
    };
    const native = KINDS.map((_, k) => DECLARATIONS.map((_, d) => (same(k * DECLARATIONS.length + d) ? '0' : '1')).join(''));
    if (process.argv.includes('--picture')) fs.writeFileSync(process.argv.at(-1), image.toPNG());
    else fs.writeFileSync(path.join(__dirname, 'looks.json'), `{"css": ${JSON.stringify(CSS)},\n"kinds": ${JSON.stringify(KINDS)},\n"declarations": ${JSON.stringify(DECLARATIONS)},\n"native": ${JSON.stringify(native)}}\n`);
    DECLARATIONS.forEach((d, i) => console.log(native.map((n) => n[i]).join(' '), d));
  } catch (e) { console.log('failed:', e); }
  app.quit();
});
