# Measurements

Taken on 30 December 2026. The first part looks at what already existed, to find out whether Diastole was worth building. [The second part](#diastoles-engine-against-nsh-the-web-view-and-electron) measures the result.

The sources of the early tests are in [experiments/](experiments/). They're a record of what was run: some paths in them are placeholders.

**Machine:** Ryzen 7950X3D, RTX 5070 plus AMD integrated graphics, Windows 11 build 26300, display at 200% scaling. Nothing ran on a Mac.

**How to read the numbers**

- *CPU* is a share of one core, for all of the app's processes.
- *Memory* is private working set, for all of the app's processes.
- Several AI agents were working on the PC during the later measurements. Expect some noise, which is why many values are ranges.

**Versions:** Blood 0.0.27, NSH 0.11.1, Rune at commit 10a7c672 (30 December), Electron 45, Svelte 5.63.1, QuickJS-ng 0.19.

## Empty or near-empty windows

| | Processes | Memory | GPU memory |
|---|---|---|---|
| Direct3D 11 window | 1 | 10 MB | 14 MB |
| NSH, text only | 1 | 15 MB | not measured |
| NSH, 40 gradient cards | 1 | 23–25 MB | 67 MB |
| Direct3D 12 window | 1 | 39–40 MB | 25 MB |
| Rune, hello example | 1 | 59 MB (94 on the first run) | 43 MB |
| Electron | 4 | 72–75 MB | 26 MB |
| System web view (WebView2) | 7 | 74 MB | 33 MB |
| Blood `ui`, small example | 1 | 91 MB | 43 MB |

## Animation stress scene

300 cards with text, each with a pulsing glow and a moving bar. 1200×800 window, so 2400×1600 real pixels.

| | Frame rate | Work per frame | CPU | Memory | GPU load |
|---|---|---|---|---|---|
| Bare Direct3D 11 test (C++) | 60 | 0.07–0.11 ms | 1.2–3.1% | 14 MB | 2% |
| Rune, shadow and slide loops | 60 | 4.9 ms median, 7.0 at p95 | 33–54% | 74–97 MB | 4% |
| Rune, two versions written for its fast path | 60 | 6.6 ms median, 8.1–8.2 at p95 | 44–45% | not measured | not measured |
| NSH, opacity and transform only | 60 | 11.7–11.9 ms | 66–82% | 45 MB | 27–38% |
| Electron, opacity and transform only | 60 | not measured | 89–140% | 172–178 MB | 2% |
| Electron, animating shadow and width | 16–21 | not measured | 150% | 233 MB | 4–5% |

- The bare Direct3D 11 test is about 40 dense lines that draw only this scene. A real engine costs more.
- Rune's own log said neither fast-path version qualified ("a cycle paint didn't record"). Someone who knows Rune well might do better.
- NSH's documentation says that on Windows it redraws every view over the changed area.

## Live swap

**NSH.** A packaged release app whose whole UI came from a signed extension, replaced 150 times:

- 150 of 150 succeeded. Median 10.8 ms, p95 13.7, maximum 17.0. The app never restarted and its own data survived.
- Memory went from 24.9 MB to about 37.8 MB and stayed there.
- Errors thrown while loading, while drawing the first time, or later from a timer: the app kept running. In the first two cases the previous UI stayed.
- An endless loop: the window still answered Windows, but no app script ran again, and one core stayed busy until the app was closed.

**Rune + PsychoScript.** Its own benchmark, run here: 2.4 ms on average for compile plus swap, state kept. A stuck script was stopped after 266 ms, and the reload after it worked.

**Native DLL and WebAssembly.** The same update handler, written in Blood:

| | Time per update |
|---|---|
| Native DLL | 34–38 µs |
| WebAssembly, with a stop button | 77 µs |
| JavaScript in V8 | 110 µs |
| JavaScript in QuickJS-ng | 629–721 µs |

- WebAssembly: 1,000 swaps at 36 µs each, no memory growth. A crash and an endless loop were both contained.
- DLL: the app crashed on exit after unloading it.

## Real Svelte without a browser

A player written by an agent, compiled with Svelte's own compiler in custom renderer mode. It ran in QuickJS on a plain in-memory tree. Nothing was drawn.

| | QuickJS-ng | V8 |
|---|---|---|
| First load, 1,895 nodes | 21–81 ms | 25–27 ms |
| Per frame: logic | 0.30 ms | 0.04 ms |
| Per frame: the visualiser's drawing code | 0.10 ms | 0.01 ms |
| Opening the heaviest view, 2,632 nodes | 31–58 ms | 6–10 ms |
| Opening lighter views | 6–34 ms | 2–4 ms |

- Script memory: 3.3–5.0 MB. Replacing the whole UI inside one script engine: 27 ms median.
- Creating nodes natively would save at most a quarter of the heaviest view's time. Most of it is Svelte's own logic.
- Svelte refuses `transition:`, `in:`, `out:`, `animate:`, most `bind:`, `<svelte:window>` and `{@html}` in this mode. A small rewriter turned the ones the agent used into plain attributes. It only stubs them: nothing animates yet.
- Svelte's compiler, itself running in QuickJS: 0.7 s for the seven files. The compiler bundle is 787 KB.

## Blood as the engine language

- 600 animations per frame, computed in Blood and in C++ side by side for about 480 frames, two runs: Blood 20.2–22.3 µs median, C++ 21.7–24.9 µs. The largest difference in any value was 0.00000006. One Blood frame took 1.2 ms.
- Its zero-allocation limit works at run time, not at compile time. The original loop never tripped it. With an allocation added on purpose, each call was refused and the app kept running.
- The library built in 1.7 s, at 68 KB.
- Blood's own hot reload doesn't build on Windows (undefined `__blood_trap_*` symbols).

## Agents building the same music player

One Opus agent per technology, one run each. The last three used the same mock data.

| | Time | Tool calls | Failed checks or builds |
|---|---|---|---|
| Plain HTML, one shot, never saw it drawn | not comparable | 18 | not applicable |
| Strict Svelte, 426-word guide | 20 min | 92 | 2 of 13 |
| NSH, its own docs | 21 min | 78 | not recorded |
| Blood `ui`, its own docs | 30 min | 130 | 4 of 28 |

Running cost while playing:

| | Frame rate | CPU | Memory | GPU load |
|---|---|---|---|---|
| Strict Svelte in Electron | 60 | 17–20% | 227–229 MB, 4 processes | up to 1% |
| NSH | 114–121, measured by its agent | 17–32% | 79–131 MB | up to 4% |
| Blood `ui` | 26–30, measured by its agent | 3–8% | 126 MB | 65–76% of the integrated GPU |

**Does the CSS subset fit what agents write?** Six agents wrote desktop UIs in unrestricted HTML: music player, system monitor, chat, settings, kanban and mission control. Of their 7,146 declarations, 98.7% use a property on the first draft of Diastole's list. This compares property names, not values.

## Diastole's engine against NSH, the web view and Electron

Taken on 30 December 2026, 19:24 to 19:35. Raw data: [tests/bench/results-2026-12-30.json](tests/bench/results-2026-12-30.json). To repeat it: `tests/bench/bench.ps1`.

**Method:** ten apps one after the other, three rounds, 6 seconds each after 3 seconds of settling. Same window size (2400×1600 real pixels), same 60 Hz screen, frames counted from outside by Windows' own tracing. The rest of the PC used 5 to 12% meanwhile. Values are medians, with the lowest and highest in brackets. *CPU* and *memory* as above; Windows' compositor is extra, because it works for every window.

| | Frame rate | CPU | Compositor on top | Memory | GPU load |
|---|---|---|---|---|---|
| **Player, Diastole** | 60 | **6.0%** (4.6–7.6) | 1.0% | 28 MB, 1 process | 2.7% |
| Player, NSH | 60 | 14.4% (12.9–17.6) | 9.8% | 81 MB, 1 process | 3.4% |
| Player, system web view (Diastole's other backend) | 60 | 16.9% (16.4–16.9) | 1.3% | 232 MB, 7 processes | 1.2% |
| Player, Electron | 60 | 17.9% (16.7–19.4) | 0.5% | 232 MB, 4 processes | 0.8% |
| **300 cards, Diastole** | 60 | **6.1%** (4.3–8.3) | 5.1% | 30 MB | 4.0% |
| 300 cards, Diastole, animating shadow and width | 60 | 8.1% (7.1–9.6) | 3.5% | 28 MB | 3.3% |
| 300 cards, NSH | 55 | 67.1% (61.2–71.0) | 5.8% | 45 MB | 36.7% |
| 300 cards, system web view | 60 | 43.3% (39.2–46.3) | 4.3% | 126 MB | 1.6% |
| 300 cards, Electron | 60 | 79.2% (76.1–81.1) | 1.3% | 185 MB | 1.5% |
| 300 cards, Electron, animating shadow and width | 23 | 149.5% (144.4–150.6) | 6.3% | 236 MB | 6.1% |

**Against the targets**, which were set before the engine was written

| | Target | Result |
|---|---|---|
| Player | at most 8% CPU, 50 MB, 60 fps | 6.0%, 28 MB, 60 fps |
| 300 cards | at most 10% CPU, 60 fps | 6.1%, 60 fps |
| Against NSH | at most half of its CPU on both scenes, same frame rate, no more memory | 42% on the player, 9% on the cards, less memory on both |

**What to keep in mind**

- The player's lead is a factor of 2.4, not more. Our worst round against NSH's best would miss "half" (7.6 against 12.9).
- The two players were written from the same brief, but they are different designs. The card scenes are the same.
- The machine is fast. Nothing was measured on a laptop, on battery or on integrated graphics.
- The code still changed a little after this measurement, so four of the apps ran again with a later version (20:13 to 20:23; after that, only the handling of window focus changed; [raw data](tests/bench/results-2026-12-30-repeat.json)). The PC was less quiet: during one round of the cards, other programs used 65% of it. Player: Diastole 6.5% (5.6–6.6), NSH 20.5% (13.9–26.0). 300 cards: Diastole 8.1% (7.3–12.2), NSH 69.1% (65.6–72.6). Memory was the same as before.

**Swapping a UI** (package already built, from the push to the new UI on the screen):

| | Our engine | System web view | NSH |
|---|---|---|---|
| Small UI, median | 45 ms | 164 ms | 10.8 ms |
| Small UI, 95% below | 47 ms | 262 ms | 13.7 ms |
| App held up meanwhile, median | 4 ms | 36 ms | not measured |
| Music player, median | 93–107 ms | 248 ms | not measured |
| Memory after 100 swaps (NSH: 150) | 20.6 → 21.8 MB | 84.9 → 102.6 MB | 24.9 → 37.8 MB |

**Does it look like Chromium?** Fourteen test pages, six of them written by agents who didn't know the engine, drawn by both and compared pixel by pixel: the mean difference is between 0.04 and 0.52 of 255. What's left is mostly the edges of letters.

## Not verified

- A real Mac. All that's known about macOS comes from GitHub's virtual machines, which have no graphics card. [docs/macos.md](docs/macos.md) has those numbers.
- Screen readers and text input methods in any of these toolkits.

## Sources

**Toolkits:** [NSH](https://github.com/longbridge/nsh) ([extensions](https://github.com/longbridge/nsh/blob/main/website/docs/extensions.md), [performance report](https://github.com/longbridge/nsh/blob/main/website/docs/performance-report.md), [embedding](https://github.com/longbridge/nsh/blob/main/website/docs/embedding.md)) · [Rune](https://github.com/anomalyco/rune) · [PsychoScript](https://github.com/anomalyco/rune/blob/dev/crates/rune-psychoscript/README.md) · [gpuix-svelte](https://github.com/khromov/gpuix-svelte) ([styling limits](https://github.com/khromov/gpuix-svelte/blob/main/docs/styling.md)) · [rvst](https://github.com/shinyobjectz-sh/rvst)

**Blood on Windows and unloading:** issues #12499, #780, #2525, #2827, #8224 and #12206 in its repository
