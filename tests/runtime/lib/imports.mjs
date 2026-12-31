// Which DLLs our binaries need, to find out whether they would start on a PC that has nothing but Windows.
import fs from 'node:fs';
import path from 'node:path';

// All of these come with Windows. The C++ runtime (VCRUNTIME140.dll and others) doesn't, though every developer's PC has it.
const known = new Set(`advapi32 bcrypt d3d11 dcomp dwmapi dwrite dxgi gdi32 imm32 kernel32 ole32 oleaut32 shell32 shlwapi user32 version
  windowscodecs ws2_32 wtsapi32`.split(/\s+/));

// Reads the names from a 64-bit binary: of the DLLs that Windows loads together with it, and of those that come later.
export function imports(file) {
  const b = fs.readFileSync(file), header = b.readUInt32LE(0x3c), optional = header + 24, sections = optional + b.readUInt16LE(header + 20);
  const place = address => {
    for (let i = 0; i < b.readUInt16LE(header + 6); i++) {
      const section = sections + 40 * i, start = b.readUInt32LE(section + 12);
      if (address >= start && address < start + b.readUInt32LE(section + 16)) return address - start + b.readUInt32LE(section + 20);
    }
  };
  const names = [];
  for (const [directory, size, name] of [[1, 20, 12], [13, 32, 4]]) {
    const address = b.readUInt32LE(optional + 112 + 8 * directory);
    if (!address) continue;
    for (let entry = place(address); b.readUInt32LE(entry + name); entry += size) {
      const text = place(b.readUInt32LE(entry + name));
      names.push(b.toString('latin1', text, b.indexOf(0, text)));
    }
  }
  return names;
}

// What is wrong with the binaries in a folder: one line for each DLL that is neither there nor a part of Windows.
export function missing(folder) {
  const files = fs.readdirSync(folder).filter(name => /\.(exe|dll)$/i.test(name)), ours = new Set(files.map(name => name.toLowerCase()));
  return files.flatMap(file => imports(path.join(folder, file))
    .filter(dll => !ours.has(dll.toLowerCase()) && !/^(api|ext)-ms-win-/i.test(dll) && !known.has(dll.toLowerCase().replace(/\.dll$/, '')))
    .map(dll => `${file} needs ${dll}, which Windows doesn't bring along`));
}
