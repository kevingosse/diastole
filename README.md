# Diastole

**A desktop UI that an AI agent can rewrite while the app is running.**

The agent writes ordinary Svelte 5, TypeScript and CSS. Diastole checks it, compiles it, and puts it into the running app between two frames. The app doesn't restart. Scroll positions, typed text and component state carry over where they still fit. If the new UI crashes, hangs or shows nothing, the previous one comes back by itself.

![The demo app, a music player whose UI an agent wrote, drawn by Diastole's engine](images/player.png)

The same UI can be drawn in two ways:

- **By the system's web view.** This is the default.
- **By Diastole's own engine**, without a browser. Its core is written in [Blood](https://github.com/anomalyco/blood), and Direct3D 11 does the drawing.

What both share is written in Blood, too: checking what a UI sends, swapping, going back. On Windows that's `diastole_core.dll`, which an app has to bring along next to `diastole.dll`. On macOS it's part of the library.

| The player above, at 60 fps | CPU, of one core | Memory |
|---|---|---|
| Diastole's engine | 6.0% | 28 MB |
| The system's web view | 16.9% | 232 MB |
| Electron | 17.9% | 232 MB |

All of this was measured on one fast desktop PC. [MEASUREMENTS.md](MEASUREMENTS.md) explains how, and compares more scenes and other toolkits.

**This is an early version.** It runs on Windows and macOS, with the same UI code. On Linux it's an experiment.

| | Windows 11 | macOS 15 and 26, Apple silicon | Linux |
|---|---|---|---|
| The system's web view | yes | [yes](docs/macos.md), but so far only tested on virtual Macs | [works, not ready for use](docs/linux.md) |
| Diastole's engine | yes | no | no |

The engine doesn't support screen readers, touch, or text from right to left; here are [its known gaps](docs/engine.md#known-gaps).

## Try it

### Windows

You need Windows 11, Visual Studio with the C++ and CMake tools, and Node.js 22.15 or newer. It was made with Visual Studio 18 and Node.js 25; older versions are untested.

```
git clone https://github.com/kevingosse/diastole
cd diastole
build.cmd
build\bin\diastole-player.exe --backend engine
```

The first build downloads its compilers (about 415 MB, compared with fixed checksums) and takes a few minutes. Blood keeps its cache in `%LOCALAPPDATA%\blood\cache`.

### macOS

You need Xcode's command line tools, CMake, and Node.js 22.15 or newer.

```
git clone https://github.com/kevingosse/diastole
cd diastole
./build.sh
build/bin/diastole-player
```

The first build downloads Blood (about 145 MB).

### Change its UI

Do it while the player plays. In a second terminal, in the same folder (on macOS with `/` instead of `\`):

```
mkdir my-ui
cd my-ui
node ..\kit\src\cli.mjs pull
```

That fetches the sources of the running UI, the app's types and its current data. Change something in `App.svelte`, then:

```
node ..\kit\src\cli.mjs push
node ..\kit\src\cli.mjs rollback
```

`push` checks the UI and puts it into the running app. `rollback` brings the previous one back.

Or let an agent do it. `node kit\src\cli.mjs guide` tells it how to write a UI and what this app offers. It can also draw previews, step through animations, and ask why an element looks the way it does. `node kit\src\cli.mjs mcp` offers the same tools as an MCP server, and `node kit\pack.mjs` packs them into one folder that works without Node.js.

## Use it in an app

The app describes its data and commands once, in a TypeScript file like [the demo's](demo/player/app.host.ts). A UI can reach nothing else: no files, no network. The app talks to it through a [C interface](runtime/include/diastole.h):

```c
dia_config config = { sizeof(dia_config) };
config.app_id = "com.example.player";
config.contract = contract;          /* made by: diastole contract app.host.ts */
config.builtin_ui = "player.dia";    /* made by: diastole build */
config.parent = window;
config.flags = DIA_ALLOW_PUSH;       /* let the agent's tools replace the UI */
config.on_event = on_event;          /* "play" was clicked, a new UI is on screen, ... */

dia_view* view = dia_open(&config);
dia_set(view, "playing", "true");
dia_set(view, "tracks[3].liked", "false");
```

[demo/player](demo/player) is a complete example.

## Read on

- [How the parts fit together](docs/architecture.md): the contract, the package, what happens during a swap
- [The engine](docs/engine.md), [macOS](docs/macos.md), [Linux](docs/linux.md), [what's written in Blood and why](docs/blood.md)
- [The guide an agent gets](kit/GUIDE.md)

**Tests:** `node tests/runtime/run.mjs` for the whole app, `npm test` in `kit` for the agent's tools. For the engine's core, in Git Bash: `. toolchain/env.sh`, then `blood test css` (or `layout`, `dom`, `paint`, `vector`, `engine`) in `engine/core`.

## Licence

[MIT](LICENSE). [Third-party notices](THIRD-PARTY-NOTICES.md) list the two things in here that come from elsewhere.
