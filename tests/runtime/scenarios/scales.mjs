// Screens have other scales than 100 % and 200 %: the engine draws the same as the web view on them, and sizes in CSS pixels
// follow. DIASTOLE_SCALE stands in for such a screen.
import { App, sleep } from '../lib/app.mjs';
import { blocks, cells, difference } from '../lib/pictures.mjs';

export const only = ['engine'];

const lines = ['solid', 'dashed', 'dotted', 'double'];
const controls = ['checkboxes', 'radio buttons', 'select', 'select with a border', 'slider', 'disabled slider', 'text field', 'button', 'text area', ...lines.flatMap(line => [1, 2, 3, 5].map(width => `${line} ${width}px`)),
  ...[1, 2, 3, 5].map(width => `outline ${width}px`), ...lines.flatMap(line => ['skewed', 'larger', 'turned'].map(way => `${way} ${line}`)),
  ...['light', 'dark'].flatMap(scheme => ['black', 'blue'].map(ground => `${scheme} disabled controls on ${ground}`)), 'larger checkbox', 'turned checkbox', 'larger radio button', 'larger select'];

export default async function (t) {
  const scales = [1, 1.25, 1.5, 1.75], shown = {}, usual = process.env.DIASTOLE_SCALE;
  await Promise.all(scales.flatMap(scale => ['web', 'engine'].map(async backend => {
    process.env.DIASTOLE_SCALE = scale;
    const app = new App(t.bin, '--data', t.path(`data-${backend}-${scale}`), '--backend', backend, '--ui', t.package('landscape'), '--paused');
    if (usual === undefined) delete process.env.DIASTOLE_SCALE; else process.env.DIASTOLE_SCALE = usual;
    t.cleanup(() => app.kill());
    const { size, scale: used } = await app.ready();
    const pictures = [];
    for (const ui of ['landscape', 'canvases', 'player', 'controls']) {
      if (ui !== 'landscape') await app.ask('push', { path: t.package(ui) });
      await sleep(700);
      const path = t.path(`${ui}-${scale}-${backend}.png`);
      await app.ask('capture', { path });
      pictures.push([ui, await blocks(path, ui === 'controls' ? cells(controls.length, 6, 120, 48, scale) : undefined)]);
    }
    shown[`${backend} ${scale}`] = { size, used, pictures };
  })));
  for (const scale of scales) {
    const web = shown[`web ${scale}`], engine = shown[`engine ${scale}`];
    t.equal([web.used, engine.used, Math.round(engine.size[0] * scale)], [scale, scale, Math.round(web.size[0] * scale)], 'scale and width');
    const [, drawn] = web.pictures.pop(), [, redrawn] = engine.pictures.pop();
    controls.forEach((name, i) => {
      const { most, at } = difference(drawn[i], redrawn[i]);
      if (process.env.ALL) t.note(`${name} at ${scale * 100} %: ${most.toFixed(1)} at ${at}`);
      t.check(most < 15, `${name} at ${scale * 100} %: ${most.toFixed(1)} of 255 apart at ${at}`);
    });
    web.pictures.forEach(([ui, picture], i) => {
      const { most, at } = difference(picture, engine.pictures[i][1]);
      t.note(`${ui} at ${scale * 100} %: at most ${most.toFixed(1)} of 255 apart, at ${at}`);
      t.check(most < 60, 'both pictures show the same');
    });
  }
}
