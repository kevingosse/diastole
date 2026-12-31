// Packs a folder with hand-written files into a .dia package (docs/architecture.md, "The package").
//
//   node pack.mjs <folder> <out.dia> [name=value ...]
//
// The folder holds ui.json ({ "name", "uses" }) next to web/ and assets/. Every package also gets web/dia.js,
// the small protocol client in packages/shared. With a folder engine/ for its styles, the same script web/app.js also
// runs in Diastole's own engine. name=value replaces {{name}} in the text files, to make variants.
import crypto from 'node:crypto';
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const here = path.dirname(fileURLToPath(import.meta.url));
const types = { '.html': 'text/html', '.js': 'text/javascript', '.css': 'text/css', '.json': 'application/json', '.svg': 'image/svg+xml', '.png': 'image/png' };

export function packFiles(header, files) {
  const list = files.map(([name, bytes]) => ({ path: name, size: bytes.length, type: types[path.extname(name)] ?? 'application/octet-stream' }));
  const json = Buffer.from(JSON.stringify({ format: 1, kit: 'tests', contract: '', created: new Date(0).toISOString(), ...header, files: list }));
  const size = Buffer.alloc(4);
  size.writeUInt32LE(json.length);
  return Buffer.concat([Buffer.from('DIA1'), size, json, ...files.map(([, bytes]) => bytes)]);
}

export function pack(folder, out, variables = {}) {
  const fill = text => text.replace(/\{\{(\w+)\}\}/g, (all, key) => variables[key] ?? all);
  const files = [];
  const add = (full, name) => {
    const bytes = fs.readFileSync(full);
    files.push([name, /\.(html|js|css|svg|json)$/.test(name) ? Buffer.from(fill(bytes.toString('utf8'))) : bytes]);
  };
  for (const top of ['web', 'engine', 'assets'])
    for (const entry of fs.existsSync(path.join(folder, top)) ? fs.readdirSync(path.join(folder, top), { recursive: true, withFileTypes: true }) : [])
      if (entry.isFile()) {
        const full = path.join(entry.parentPath, entry.name);
        add(full, path.relative(folder, full).replaceAll('\\', '/'));
      }
  const shared = name => path.join(here, 'packages/shared', name);
  add(shared('dia.js'), 'web/dia.js');
  if (fs.existsSync(path.join(folder, 'engine')))
    files.push(['engine/ui.js', Buffer.from([shared('engine.js'), shared('dia.js'), path.join(folder, 'web/app.js')].map(file => fs.readFileSync(file, 'utf8')).join('\n'))]);
  const { name, uses } = JSON.parse(fill(fs.readFileSync(path.join(folder, 'ui.json'), 'utf8')));
  const bytes = packFiles({ name, uses }, files);
  fs.mkdirSync(path.dirname(out), { recursive: true });
  fs.writeFileSync(out, bytes);
  return { path: path.resolve(out), id: crypto.createHash('sha256').update(bytes).digest('hex').slice(0, 12), name };
}

if (process.argv[1] && path.resolve(process.argv[1]) === fileURLToPath(import.meta.url)) {
  const [folder, out, ...rest] = process.argv.slice(2);
  if (!folder || !out) {
    console.error('usage: node pack.mjs <folder> <out.dia> [name=value ...]');
    process.exit(2);
  }
  console.log(JSON.stringify(pack(folder, out, Object.fromEntries(rest.map(v => v.split(/=(.*)/s).slice(0, 2))))));
}
