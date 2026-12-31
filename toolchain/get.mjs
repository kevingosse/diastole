// Downloads what the native parts are built with, into this folder, in the versions Diastole is pinned to. About 415 MB on
// Windows. macOS and Linux only need Blood (about 145 MB), and a clang that is installed already.
//
//   node toolchain/get.mjs
//
// Every download is compared with a known SHA-256 before anything in it is used. build.cmd and build.sh call this, too:
// whatever is already here isn't downloaded again.
import { spawn } from "node:child_process";
import { createHash } from "node:crypto";
import fs from "node:fs";
import path from "node:path";
import { text } from "node:stream/consumers";
import { pipeline } from "node:stream/promises";
import zlib from "node:zlib";

// `only`: patterns for tar, to unpack a part of an archive. `take`: what to keep, and what it's called here.
const BLOOD = {
  "win32-x64": ["windows-x86_64.zip", "38552892462cdf22eb3e1cf50a91ad9946105e298c2b87b2864ae0acc6eb0051"],
  "darwin-arm64": ["macos-arm64.tar.gz", "cc95dee3f8a31e936fe7514a99278d6b0498cbb72079a117b37cb08515e1ce2a"],
  "linux-x64": ["linux-x86_64.tar.gz", "cf8ed8424b7a6bf28425c3464ba9f4d4c005bd0a3c424a14df612ece0e28878a"],
  "linux-arm64": ["linux-arm64.tar.gz", "ad4bcbe4fe12e65ca046b0d20f3ee0da6071c7149c9a466cf1626da9133971a8"],
};
const system = `${process.platform}-${process.arch}`, windows = process.platform === "win32";
const [archive, sha256] = BLOOD[system] ?? [];

const PARTS = [
  { name: "blood", what: "Blood 0.0.27", url: `https://github.com/anomalyco/blood/releases/download/v0.0.27/blood-0.0.27-${archive}`, sha256 },
];
if (windows) PARTS.push(
  {
    name: "llvm", what: "LLVM 23.1.7, only what Blood compiles and links with",
    url: "https://github.com/llvm/llvm-project/releases/download/llvmorg-23.1.7/clang+llvm-23.1.7-x86_64-pc-windows-msvc.tar.zst",
    sha256: "525654af41500b4ead89a02f1657d23fc1351ffb3950a936155fd19bf77c5322",
    only: ["clang.exe", "lld-link.exe", "lld.exe", "llvm-ar.exe", "llvm-lib.exe"].map((tool) => `*/bin/${tool}`).concat("*/lib/clang/*"),
    inside: true,
  },
  {
    name: "quickjs", what: "QuickJS-ng 0.19.0",
    url: "https://github.com/quickjs-ng/quickjs/archive/refs/tags/v0.19.0.tar.gz",
    sha256: "99e20b45dc75293abad3a795957de1a5302e16bdbc707c93550aaf20c9891baf",
    inside: true,
  },
  {
    name: "webview2", what: "WebView2 SDK 1.0.4443.33",
    url: "https://www.nuget.org/api/v2/package/Microsoft.Web.WebView2/1.0.4443.33",
    sha256: "a570cb0767db31c525040c4f889aa32cedbd71ff92d5fc2e0e98b85f9530d44b",
    take: { "build/native/include": "include", "build/native/x64": "x64", "LICENSE.txt": "LICENSE.txt" },
  },
);
const MARK = ".sha256";  // in every finished folder: the archive it came from

const here = import.meta.dirname, at = (...names) => path.join(here, ...names);
const remove = (what) => fs.rmSync(what, { recursive: true, force: true, maxRetries: 5 });

async function download({ url, sha256, what }, file) {
  const answer = await fetch(url);
  if (!answer.ok) throw new Error(`${what}: ${url} answered ${answer.status}`);
  const hash = createHash("sha256"), out = fs.openSync(file, "w");
  try {
    for await (const piece of answer.body) { hash.update(piece); fs.writeSync(out, piece); }
  } finally {
    fs.closeSync(out);
  }
  const found = hash.digest("hex");
  if (found !== sha256) throw new Error(`${what}: ${url} isn't the file it was.\n  expected ${sha256}\n  found    ${found}`);
}

async function unpack({ url, only = [], inside, what }, file, to) {
  fs.mkdirSync(to);
  const zstd = url.endsWith(".zst");
  // The tar that comes with Windows: it reads zip files as well, which the one of Git Bash doesn't. LLVM's archive is
  // packed with a larger window than it accepts, so Node unpacks that layer.
  const tar = spawn(windows ? path.join(process.env.SystemRoot, "System32", "tar.exe") : "tar", ["-xf", zstd ? "-" : file, "-C", to, ...(inside ? ["--strip-components=1"] : []), ...only.map((p) => `--include=${p}`)]);
  const end = new Promise((yes, no) => tar.on("error", no).on("close", yes)), complaint = text(tar.stderr);
  if (zstd) await pipeline(fs.createReadStream(file, { highWaterMark: 1 << 22 }), zlib.createZstdDecompress({ params: { [zlib.constants.ZSTD_d_windowLogMax]: 31 } }), tar.stdin);
  if ((await end) !== 0) throw new Error(`${what}: can't unpack it. ${(await complaint).trim()}`);
}

async function get(part) {
  const { name, what, sha256, take } = part, mark = at(name, MARK);
  if (fs.existsSync(mark) && fs.readFileSync(mark, "utf8").trim() === sha256) return;
  console.log(`${what} ...`);
  const file = at(`${name}.download`), all = at(`${name}.all`), fresh = at(`${name}.new`);
  try {
    [file, all, fresh].forEach(remove);
    await download(part, file);
    await unpack(part, file, all);
    if (take) {
      fs.mkdirSync(fresh);
      for (const [from, to] of Object.entries(take)) fs.renameSync(path.join(all, from), path.join(fresh, to));
    } else {
      fs.renameSync(all, fresh);
    }
    fs.writeFileSync(path.join(fresh, MARK), sha256 + "\n");
    remove(at(name));
    fs.renameSync(fresh, at(name));
  } finally {
    [file, all, fresh].forEach(remove);
  }
  console.log(`${what}: done`);
}

const problem = !archive ? `There is no Blood for this system (${system}), and Diastole's core is written in it.`
  : windows && !zlib.createZstdDecompress ? "This needs Node.js 22.15 or newer." : "";
if (problem) {
  console.error(problem);
  process.exit(1);
}
const failed = (await Promise.allSettled(PARTS.map(get))).filter((r) => r.status === "rejected");
for (const { reason } of failed) console.error(reason.message);
process.exitCode = failed.length ? 1 : 0;
