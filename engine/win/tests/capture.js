// Captures the scenes from Chromium, as reference for dia_win_tests. No window appears on the screen.
//
//   dia_win_tests html <folder>
//   electron capture.js 1 <folder> reference
//   electron capture.js 2 <folder> reference
const { app, BrowserWindow } = require('electron');
const path = require('path'), fs = require('fs');

const [scale, scenes, output] = process.argv.slice(2);
const only = process.argv.slice(5);
app.setPath('userData', path.resolve(scenes, 'profile'));
app.commandLine.appendSwitch('force-device-scale-factor', scale);
app.commandLine.appendSwitch('force-color-profile', 'srgb');
app.commandLine.appendSwitch('disable-lcd-text');       // grayscale antialiasing, like ours
setTimeout(() => { console.log('Gave up'); app.exit(1); }, 100000);

app.whenReady().then(async () => {
  const window = new BrowserWindow({ width: 1000, height: 800, useContentSize: true, show: false, frame: false,
    webPreferences: { offscreen: { deviceScaleFactor: Number(scale) } } });
  for (const { name, width, height } of JSON.parse(fs.readFileSync(path.resolve(scenes, 'scenes.json'), 'utf8'))) {
    if (only.length && !only.includes(name)) continue;
    await window.loadFile(path.resolve(scenes, name + '.html'));
    await window.webContents.executeJavaScript(
      'document.fonts.ready.then(() => new Promise(done => requestAnimationFrame(() => requestAnimationFrame(done))))');
    await new Promise(done => setTimeout(done, 200));
    const picture = await window.webContents.capturePage({ x: 0, y: 0, width, height });
    fs.writeFileSync(path.resolve(output, `${name}@${scale}x.png`), picture.toPNG({ scaleFactor: Number(scale) }));
  }
  app.exit(0);
});
