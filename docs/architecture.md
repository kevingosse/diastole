# Diastole: architecture

How the parts fit together, and the exact contracts between them.

## Parts

```
      agent's side                                 app's side
 ┌──────────────────────┐                 ┌──────────────────────────────────┐
 │ kit/  `diastole` CLI │  package (.dia) │ runtime/  diastole.dll, C API    │
 │  check, shot,        │ ──────────────► │  swap, rollback, watchdog,       │
 │  explain, push,      │  control pipe   │  contract checks, control pipe   │
 │  rollback, MCP       │ ◄────────────── │   │                              │
 └──────────────────────┘    reports      │   ├─ web surface                 │
                                          │   └─ engine surface              │
                                          └──────────────────────────────────┘
```

| Folder | Language | What it is |
|---|---|---|
| `kit/src/` | JavaScript | The agent's tools: checker, compiler, previews, push, as a command line and an MCP server. `node kit/pack.mjs` puts them into one folder (`build/kit`, 154 MB) that needs no installed Node.js: an app can bring it along or offer it as a download. |
| `kit/web/`, `kit/engine/` | JavaScript | What goes into every package beside the UI itself: the bridge to the app, and for the engine the Svelte renderer |
| `runtime/core/` | Blood | The runtime's core: contract checks, packages, the app's data, swaps and rollbacks, the tools' requests. It knows nothing about any system. On Windows it's `diastole_core.dll`, which has to be next to `diastole.dll`. Elsewhere it's a part of the library. More in [blood.md](blood.md). |
| `runtime/` | C++20, Objective-C++ | The library an app links to, `diastole.dll` or `libdiastole.dylib`. `src/core.cpp` ties it to the core, `src/` has what all systems share, `src/win/`, `src/mac/` and `src/posix/` the rest. `preview/` is the program that draws previews. |
| `engine/core/` | Blood | CSS, layout, animation, painting. No platform calls. More in [engine.md](engine.md). |
| `engine/win/` | C++20, HLSL | Direct3D 11, DirectWrite, windows and input |
| `engine/script/`, `engine/host/` | C++20 | QuickJS-ng, and the thread that ties script, core and drawing together |
| `demo/` | C++ | A music player app that uses the runtime, for tests and demos. |
| `tests/` | mixed | Swap torture tests, input and field tests on both backends, measurements against other toolkits |
| `toolchain/` | | `get.mjs` downloads the pinned versions of Blood, LLVM, QuickJS-ng and the WebView2 SDK into it. |

Words used everywhere:

- **Package**: one compiled UI, a single `.dia` file.
- **Surface**: one running UI (a web view, or an engine instance). Two exist during a swap.
- **Backend**: what surfaces are made of. `DIA_BACKEND_WEB` is the system's web view, `DIA_BACKEND_ENGINE` our engine. `DIA_BACKEND_AUTO` is the web view for now; the environment variable `DIASTOLE_BACKEND=engine` switches such an app to the engine, and on a PC without the WebView2 runtime it's the engine, too. The same package runs on both. On Windows, `DIASTOLE_SCALE=1.25` draws as if the screen had that scale, to try it out. The engine only exists on Windows. On a PC where it can't run, a web view draws the UI and the log says why: Direct3D doesn't work there at all, `diastole_engine.dll` is missing, or the processor has no AVX2, which Blood's compiler takes for granted.
- **Contract**: the data and commands the app offers to its UI.
- **Kept state**: view state carried from the old UI to the new one (`$state`, scroll positions, typed text).

## Why it's built this way

| Choice | Reason |
|---|---|
| Svelte 5, in a strict subset | Agents know it well, and Svelte has an official way to plug in another renderer. What the engine wouldn't draw like a browser is an error with a suggested fix, never silently ignored. |
| QuickJS-ng | Small, and it can be stopped at any time. Per frame it's fast enough, because animations don't run in the script. |
| The engine keeps the scene | If nothing moves, there's no work. If something moves, only the engine works, not the script. |
| Blood for both cores | As fast as C++ in the inner loop, with bounds checks, and what a UI or a package sends is input that nobody has checked. It's young and changes often, so its version is pinned, and there's a C interface on both sides: a core could be replaced without touching any UI. A mistake in the runtime's core doesn't take the app with it: the session starts again, and the app's data are still there. |
| Direct3D 11 | An empty window takes 10 MB, against 39 MB with Direct3D 12. |
| A C interface to the app | Every language can call it. |
| Chromium as the referee | Every feature is drawn by both and compared, so agents can rely on what they know about CSS. |

## The contract

The app author describes the app once, as TypeScript, in `app.host.ts`:

```ts
/** A song in the library. */
export interface Track { id: string; title: string; durationSec: number; liked: boolean }

/** The running app. */
export interface App {
  readonly tracks: Track[];
  readonly currentId: string | null;
  /** 48 magnitudes 0..1, refreshed every frame while playing. */
  readonly spectrum: Float32Array;
  play(id?: string): void;
  search(text: string): Promise<Track[]>;
}
```

- `readonly` members are **data**: the app pushes them, the UI sees them change by itself.
- Methods are **commands**. `void` ones are fire and forget. `Promise<T>` ones get an answer.
- `Float32Array` members are **streams**: high-rate numbers read while drawing. They never trigger updates.
- Allowed types: `string`, `number`, `boolean`, `null`, literals, unions, arrays, optional members, `Record<string, T>`, object types and named interfaces, which may extend each other.

`diastole contract app.host.ts` writes `contract.json`:

```json
{ "format": 1, "hash": "…",
  "types": { "Track": { "k": "object", "fields": { "id": { "k": "string" }, "liked": { "k": "boolean" } }, "optional": [] } },
  "data": { "tracks": { "k": "array", "of": { "k": "ref", "name": "Track" } }, "currentId": { "k": "union", "of": [{ "k": "string" }, { "k": "null" }] } },
  "streams": { "spectrum": { "length": 48 } },
  "commands": { "play": { "params": [{ "name": "id", "type": { "k": "string" }, "optional": true }], "returns": null },
                "search": { "params": [{ "name": "text", "type": { "k": "string" } }], "returns": { "k": "array", "of": { "k": "ref", "name": "Track" } } } },
  "source": "the original TypeScript" }
```

Two more files next to `app.host.ts` make previews work without the app:

- `app.data.json`: sample data, one field per data member. `diastole pull` replaces it with what the running app has.
- `app.mock.ts` plays the app's part when a previewed UI calls a command. It exports a function that takes the data and returns the commands, plus an optional `frame(app, t)`, called before every frame. `diastole contract` puts its source into the contract as `mock`, so that agents who only have the running app get it as well.

Type kinds: `string number boolean null literal(value) array(of) object(fields, optional) record(of) union(of) ref(name)`. A stream's length comes from a `@length 48` tag in its comment, or the first number in it.

The runtime checks every command's arguments against the contract **before** the app sees them. A UI is never trusted.

The comments are what an agent reads about the app, so everything it can't see belongs there. Above all: does the window have the system's title bar, or does the UI have to draw one, with its buttons? Then `App`'s comment should say so, and the contract needs commands like `minimize` and `close`.

## The package

One file: `DIA1`, a little-endian `u32` header length, the header as UTF-8 JSON, then the raw bytes of every file back to back.

```json
{ "format": 1, "name": "ostinato", "created": "2026-12-30T12:00:00Z", "kit": "0.1.0", "contract": "hash of the contract it was built for",
  "uses": { "data": ["tracks"], "streams": ["spectrum"], "commands": ["play"] },
  "files": [ { "path": "web/index.html", "size": 512, "type": "text/html" } ] }
```

Offsets follow from the order and sizes. A package's id is the first 12 hex digits of its SHA-256.

- `web/`: what a web surface loads. Entry point `web/index.html`.
- `engine/`: what the engine loads: `engine/ui.js`, `engine/ui.css`.
- `src/`: the sources, so that an agent can always continue from the UI that's running.
- `assets/`: images and fonts, used by both.

A package is accepted when the app still offers everything in `uses`. A different contract hash alone isn't a reason to refuse.

`diastole push` makes a package and sends it. `diastole build` writes one to a file: the built-in UI an app is shipped with.

## Runtime and UI messages

The same JSON messages go to every kind of surface. In a web view they travel as strings through `chrome.webview` (or `webkit.messageHandlers.dia`). In the engine they're direct calls.

**Runtime to UI**

| Message | Meaning |
|---|---|
| `{"t":"start","data":{…},"state":{…}\|null,"reason":"launch\|swap\|rollback\|preview"}` | The answer to `hello`. Mount now. |
| `{"t":"set","p":"tracks[3].liked","v":true}` | Data changed at a path. A bare name replaces the whole value. |
| `{"t":"splice","p":"queue","i":0,"n":1,"v":[…]}` | Remove `n` items at `i`, then insert `v` |
| `{"t":"batch","m":[…]}` | Several messages, applied together |
| `{"t":"ret","id":7,"v":…}` / `{"t":"fail","id":7,"e":"…"}` | A command's answer |
| `{"t":"ping","n":12}` | Answer with `pong`, after everything that the user did before |
| `{"t":"keep"}` | Answer with `state` |
| `{"t":"shown"}` | This UI is now on screen |

**UI to runtime**

| Message | Meaning |
|---|---|
| `{"t":"hello","v":1}` | The script has loaded |
| `{"t":"mounted","marks":42,"ms":31,"kept":5}` | The first frame is laid out. `marks` counts visible things; 0 means blank. `kept`: how many `$state` variables took over their old value. |
| `{"t":"call","m":"play","a":["t3"],"id":7}` | A command. `id` only if it returns something. |
| `{"t":"pong","n":12}` | |
| `{"t":"state","v":{…}}` | Kept state, opaque to the runtime |
| `{"t":"log","l":"info\|warn\|error","m":"…"}` | Console output and caught errors |
| `{"t":"fatal","m":"…"}` | The UI can't continue |
| `{"t":"blank"}` | It was visible and now shows nothing |

**Streams** don't use messages. The runtime writes into shared memory and the UI reads the latest values. In WebView2 that's one shared buffer, posted with `{"streams":{"spectrum":[0,48]}}` (offset and length, in floats) as its extra data. WebKit has no such thing: there the numbers go to the page as text, at most one message at a time, and the bridge copies them into an array that stays the same.

**Moving the window.** A UI that draws its own title bar marks it with `app-region: drag`. WebView2 and the engine know that property. WebKit drops it, so the kit repeats it as `--app-region`, and the runtime looks for that one when the mouse is pressed.

## How a swap works

A is the running UI, B the new one.

1. Read B's package. Refuse it if it's malformed, or uses something the app doesn't offer.
2. Create surface B, invisible, in its **own process** (engine: its own script engine). A keeps running and stays interactive.
3. Wait for `hello`. Ask A for its kept state (`keep`, 2 s at most). Send B `start` with a copy of the app's data and that state. From here, data changes go to both.
4. Wait for `mounted`.
5. If B failed, hung, crashed or is blank **and** had received kept state, try once more without it. An old view state may not fit the new UI. If it fails again, drop B and report why. A was never touched.
6. Otherwise show B and hide A in the same frame, move the keyboard focus, send `shown`. Before that, a web view has to say that its picture is ready. On macOS that takes two frames, or eight if the graphics card draws; [macos.md](macos.md) explains why.
7. The user may have clicked something in A just before that, and A may have been too busy to get to it. So what A calls still counts, until it has answered two `ping`s in a row and called nothing before either, or for 2 seconds.
8. Then A sleeps for 30 seconds, ready to come back at once. What it calls in its sleep is refused. After that, only its package is kept.

**Time limits:** `hello` 5 s, `mounted` 3 s after `start`.

**Watching the live UI.** While visible, it gets a `ping` every second. It has failed when it doesn't answer for 3 s, its process dies, or it sends `fatal` or `blank`. The runtime then brings back the previous UI (A itself if it's still alive, otherwise its package), or the built-in one if that fails too. A package that failed this way is never loaded automatically again.

**The reserved key** is Ctrl+Shift+F12 (Cmd+Shift+F12 on macOS): the previous UI comes back. Twice within two seconds: the built-in UI. The runtime handles it itself, so it works when the UI is stuck. The UI that has to go gets no time to finish anything (step 7).

**At startup** the runtime loads the last UI that was running well, otherwise the built-in one.

## Control pipe

Only if the app sets `DIA_ALLOW_PUSH`. The runtime listens on a named pipe (`\\.\pipe\diastole.<app_id>.<pid>`) that only the current user can open. On other systems it's a Unix socket in the user's own temporary folder, `diastole.<pid>.<first 8 hex digits of the app id's SHA-256>.sock`, because the path of a socket may only be about 100 characters long. It announces itself with a file, `<user data>/Diastole/running/<app_id>.<pid>.json` (`<user data>` is `%LOCALAPPDATA%` or `~/Library/Application Support`): `{"app":"…","pid":1,"pipe":"…","title":"…"}`.

One JSON object per line. Requests carry `id` and `op`; answers carry the same `id` and `ok`, then either the result's fields or `error`.

| `op` | Result |
|---|---|
| `info` | `app`, `contract` (the whole JSON), `current` and `history` (packages: `id`, `name`, `created`, `status`), `size` (window, CSS pixels), `scale`, `backend` (`web` or `engine`) |
| `push` with `path` | Runs a swap. `result`: `swapped` or `rejected`, `reason`, `ms`, `stateReset`, `log` (what the UI logged while starting) |
| `rollback`, `reset` | Previous UI, or built-in UI |
| `pull` | `path` of the running package's file, to read its sources |
| `data` | A snapshot for previews: `data`, all app data, and `streams`, their latest numbers |
| `state` | The UI's kept state |
| `log` with `since` | `log`, the lines after that number: `n` (number), `l` (level), `m` (text), `ui` (package), `ago` (in ms). `last`: where to go on. |
| `capture` with `path` | Writes a PNG of the live UI |
| `perf` with `ms` | Measures for that long: `cpuPercent` and `memoryMB` first, then `fps`, `frameMsMedian` and `frameMsP95`, because counting frames makes a UI draw even when it has nothing to do. `screensAsleep` is true if the screens are off or the computer is locked: the system takes only a few frames per second then |

## Preview driver

`diastole-preview` shows a package off screen for the kit. It speaks JSON lines on standard input and output, and stays open between commands.

| `op` | Fields | Result |
|---|---|---|
| `open` | `package`, `size` [w, h] in CSS pixels, `scale`, `data`, `state`, `streams` (name to array of numbers), `init` (JavaScript that runs before anything else in the page) | `marks`, `log` |
| `eval` | `js`, an expression that may return a promise | `value`, as JSON |
| `mouse` | `type` (`move down up wheel`), `x`, `y`, `button`, `dx`, `dy`, `clicks` | |
| `key` | `type` (`down up`), `key` (DOM `key` value), `mods` | |
| `text` | `text` | |
| `capture` | `path`, optional `clip` [x, y, w, h] | |
| `log` | | Messages since the last call |
| `calls` | | Commands the UI called since the last time |
| `close` | | |

Every request also has an `id`, repeated in the answer next to `ok`, and `error` when `ok` is false. The kit puts everything clever on top: the controllable clock, clicks by selector, film strips, explanations.
