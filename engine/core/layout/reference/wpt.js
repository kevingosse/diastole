// Trees from Web Platform Tests: every test page of the suites below that our engine can lay out. Only the computed styles
// are taken from a page. What its author expects isn't, since Chromium itself is the reference.
const { open, call, fs, path } = require('./browser.js');

const SUITES = ['css-flexbox', 'css-grid', 'css-align', 'css-sizing', 'css-position', 'css-overflow', 'css-inline', 'css-text', 'css-display', 'css-box', 'CSS2'];
const OTHER = /-ref\.|-ref-|-crash|-print|-manual|(^|\/)(support|reference|resources|tools|parsing|animations?|test-plan|subgrid|grid-lanes|crashtests)\//;
const MOST_NODES = 250;

function* pagesIn(dir) {
  for (const e of fs.readdirSync(dir, { withFileTypes: true }).sort((a, b) => (a.name < b.name ? -1 : 1))) {
    const at = path.join(dir, e.name);
    if (e.isDirectory()) yield* pagesIn(at);
    else if (/\.(html|htm|xht)$/.test(e.name)) yield at;
  }
}

/** A window for pages from elsewhere: they reach neither the network nor the screen. */
async function openSealed() {
  const win = await open(800, 600, { partition: 'pages', sandbox: true, contextIsolation: true, disableDialogs: true });
  win.webContents.setWindowOpenHandler(() => ({ action: 'deny' }));
  win.webContents.session.setPermissionRequestHandler((_, __, answer) => answer(false));
  win.webContents.session.webRequest.onBeforeRequest(({ url }, answer) => answer({ cancel: !/^(file|data|blob|about|devtools):/.test(url) }));
  return win;
}

const within = (ms, promise) => Promise.race([promise, new Promise((_, fail) => setTimeout(() => fail(new Error('too slow')), ms))]);

/** [{name, width, height, nodes}] from the checkout in `dir`. `clean` replaces characters that the font of the tests lacks. */
async function collect(dir, clean, suites = SUITES) {
  const pages = suites.flatMap((s) => [...pagesIn(path.join(dir, 'css', s))]).map((file) => ({ file, name: path.relative(path.join(dir, 'css'), file).replaceAll('\\', '/') })).filter((p) => !OTHER.test(p.name));
  const code = fs.readFileSync(path.join(__dirname, 'page.js'), 'utf8');
  const found = new Array(pages.length), left = {};
  const skip = (why) => { left[why] = (left[why] ?? 0) + 1; };
  let next = 0;
  const work = async () => {
    let win = await openSealed();
    while (next < pages.length) {
      const i = next++, p = pages[i];
      try {
        await within(10000, win.loadFile(p.file).catch(() => {}));
        await within(5000, call(win, () => new Promise((done) => setTimeout(done, 30))));
        await within(5000, win.webContents.executeJavaScript(code));
        const { nodes, problems } = await within(10000, call(win, () => reference.snapshot(document.documentElement)));
        if (problems.length) skip(/^(align|justify|text|white|display)/.test(problems[0]) ? problems[0] : problems[0].split(':')[0]);
        else if (nodes.length > MOST_NODES) skip('too large');
        else if (nodes.length < 4) skip('empty');
        else found[i] = { name: p.name, width: 800, height: 600, nodes: clean(nodes) };
      } catch (e) {
        skip(e.message.split('\n')[0].slice(0, 60));
        win.destroy();
        win = await openSealed();
      }
    }
    win.destroy();
  };
  await Promise.all(Array.from({ length: 6 }, work));
  // Many pages differ only in what their scripts check.
  const seen = new Set();
  const out = found.filter((c) => { if (!c) return false; const text = JSON.stringify(c.nodes); if (seen.has(text)) { skip('same as another'); return false; } seen.add(text); return true; });
  console.log(`${pages.length} pages, left out: ${Object.entries(left).sort((a, b) => b[1] - a[1]).map(([k, v]) => `${v} ${k}`).join(', ')}`);
  return out;
}

module.exports = { collect };
