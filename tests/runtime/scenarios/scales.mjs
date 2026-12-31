// Screens have other scales than 100 % and 200 %: the engine draws the same as the web view on them, and sizes in CSS pixels
// follow. DIASTOLE_SCALE stands in for such a screen.
import { App, sleep } from '../lib/app.mjs';
import { blocks, difference } from '../lib/pictures.mjs';

export const only = ['engine'];

export default async function (t) {
  const scales = [1, 1.25, 1.5, 1.75], shown = {};
  await Promise.all(scales.flatMap(scale => ['web', 'engine'].map(async backend => {
    process.env.DIASTOLE_SCALE = scale;
    const app = new App(t.bin, '--data', t.path(`data-${backend}-${scale}`), '--backend', backend, '--ui', t.package('landscape'), '--paused');
    delete process.env.DIASTOLE_SCALE;
    t.cleanup(() => app.kill());
    const { size, scale: used } = await app.ready();
    const pictures = [];
    for (const ui of ['landscape', 'canvases', 'player']) {
      if (ui !== 'landscape') await app.ask('push', { path: t.package(ui) });
      await sleep(700);
      const path = t.path(`${ui}-${scale}-${backend}.png`);
      await app.ask('capture', { path });
      pictures.push([ui, blocks(path)]);
    }
    shown[`${backend} ${scale}`] = { size, used, pictures };
  })));
  for (const scale of scales) {
    const web = shown[`web ${scale}`], engine = shown[`engine ${scale}`];
    t.equal([web.used, engine.used, Math.round(engine.size[0] * scale)], [scale, scale, Math.round(web.size[0] * scale)], 'scale and width');
    web.pictures.forEach(([ui, picture], i) => {
      const { most, at } = difference(picture, engine.pictures[i][1]);
      t.note(`${ui} at ${scale * 100} %: at most ${most.toFixed(1)} of 255 apart, at ${at}`);
      t.check(most < 60, 'both pictures show the same');
    });
  }
}
