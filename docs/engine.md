# The engine

Draws a Svelte UI without a browser. This page says which part does what, how the parts meet, and which rules are easy to break. The types are the reference: `engine/core/dom/*.blood`, and in `engine/include` `dia_engine.h` (the core), `dia_script.h` (what a script writes) and `dia_gpu.h` (what gets drawn).

## From a click to a picture

```
             script's thread                                   window's thread (one per UI)
  Svelte ──► kit/engine ──► commands ──► Document ◄── input, clock, size
                 ▲                          │
                 │                          ▼
                 └──── events ◄──── core: css ─► layout ─► paint ─► dia_frame ──► Direct3D 11
```

1. The script changes its tree. At the end of the task everything it did goes over in one piece, as commands.
2. The core carries them out: `css` restyles what's dirty and moves animations on, `layout` lays out what's dirty, `paint` turns it into the flat arrays of a `dia_frame`.
3. The graphics layer uploads and draws only the part that changed.
4. What the user did goes back to the script as events.

If nothing is dirty and nothing moves, there's no frame at all.

**Two threads, one core.** Both threads call the core, one at a time, and neither holds it for longer than one such step. An endless loop in the script therefore never stops the window: animations go on, and the runtime can replace the UI. A click whose default action the script may prevent waits for its answer; everything behind it queues up.

**One graphics device per app.** All UIs of an app share the Direct3D device, the glyph atlas and the pictures (`Graphics` in `engine/win/gpu.cpp`). A second UI costs its window and its own memory, not another 4 MB and 36 driver threads.

## Parts

| Part | Language | Job |
|---|---|---|
| `kit/engine/` | JavaScript | Svelte's renderer, events, the DOM functions a UI may use, `<select>`, canvas recording. Compiled into every package. |
| `engine/script/` | C++ | QuickJS on its own thread, timers, the canvas API |
| `engine/core/dom` | Blood | Shared types: document, styles, boxes, text service |
| `engine/core/css` | Blood | Parses, matches, cascades, computes, animates |
| `engine/core/layout` | Blood | Block, inline, flex, grid, absolute, sticky, form controls |
| `engine/core/vector` | Blood | Paths: parse, flatten, stroke, fill |
| `engine/core/paint` | Blood | Builds the `dia_frame`; SVG, canvas, controls, scrollbars; what can be hit |
| `engine/core/engine` | Blood | Ties it together: commands, focus, text fields, scrolling, pointer, events, the C API |
| `engine/win/` | C++, HLSL | Direct3D 11, DirectWrite for fonts and shaping, atlas, pictures |
| `engine/host/` | C++ | `Document`: one UI with its two threads. `View`: its window, input methods, frame timing |

`blood check` in `engine/core` checks all packages, `blood test <package>` tests one. `build.cmd` in the project folder builds everything.

**Chromium decides what is right.** Every package gets the same input as Chromium and compares numbers or pixels. The expected values are saved next to the tests, so running them needs no browser. Rules that aren't written down anywhere were found by asking Chromium, and a comment says so.

## What each package promises

**`css`.** `Engine.update(doc, now)` brings all styles up to date and returns whether something still moves. It marks what it changed: `DIRTY_LAYOUT`, `DIRTY_PAINT`, or `DIRTY_MOVE` if only transform or opacity changed. It creates and removes the nodes of `::before`, `::after` and `::placeholder`. What a style sheet asks for and the engine doesn't know is in `Sheet.problems`; the kit refuses it before it gets this far.

**`layout`.** `Layout.run(doc)` writes `Doc.boxes` and `Doc.lines`. Work is proportional to what changed: a subtree whose inputs are the same isn't visited. Positions are CSS px, rounded where Chromium rounds, which depends on the display's scale.

**`paint`.** Walks the document in CSS painting order and appends to the arrays of `dia_frame`. It records what can be hit in the same order, so drawing and hit testing never disagree. It keeps the filled shapes of SVG paths and canvases as long as nothing but their colour or place changes.

**`engine`.** Carries out commands, answers questions about sizes and styles, and reports events. `Engine.settle()` brings styles and layout up to date without drawing: anything that reads a size calls it first.

## Special elements

- **Form controls** are drawn by `paint/controls.blood` like Chromium's, as long as the page doesn't style them (`Style.native_look`).
- **`<select>`** lives in the script (`kit/engine/select.js`). The engine only sees `dia-label` (what's chosen) and `dia-widths` (all labels, for the width). The open list is a `dia-popup` at the end of the document. The options are put under `dia-options` for a moment when it opens, to find out how the page styles them.
- **`<input type="range">`** has a track and a thumb as child nodes that the page can style (`engine/parts.blood`).
- **Selecting and moving in text fields** (`engine/field.blood`, `engine/words.blood`) follows Chromium's rules for Windows, read in its source. `tests/runtime/scenarios/clicks.mjs` does the same random clicks, drags and keys in both and compares what's selected; its comments name what isn't copied.
- **Scrollbars** are Chromium's standard ones, measured in `paint/scrollbar.blood`.
- **3D.** Elements with a 3D transform are drawn flat into a sheet first, then tilted (`DIA_SHEET`). Sheets are sorted by the depth of their middle.
- **`<canvas>`** records what the script draws and hands over the recording, so a canvas is as sharp as the display.

Names that begin with `dia-` belong to the engine. `*`, `:first-child` and the like in a page's own style sheet don't see them.

## Script commands

A list of `u32` words plus one block of UTF-8 text. Texts are (offset, length) pairs. The script chooses the numbers of its nodes, from 2 on. `engine/include/dia_script.h` has the exact layout.

| | |
|---|---|
| Tree | `ELEMENT TEXT MOVE REMOVE SET UNSET DATA` |
| Events | `WANTS` (which kinds somebody listens to), `OBSERVE` (sizes), `CAPTURE` (pointer), `ANSWER` (may the default action happen?) |
| Animation | `ANIMATE CANCEL FINISH_ALL` |
| Scrolling, focus | `SCROLL REVEAL FOCUS BLUR SELECT` |
| Drawing | `CANVAS` |

## When a UI ends

`~View` returns at once, even if the script is stuck. Its threads end by themselves; until then they keep what they use. Only the last view of an app waits for all threads. Each script has a private heap (`PrivateHeap`), which goes back to Windows as a whole. After 100 swaps an app has the memory it had after a few.

What can't be saved: the engine runs in the app's process, so a crash in QuickJS or in the C++ parts takes the app with it. Traps in Blood don't; they end the UI, and the runtime brings back the previous one.

## Budgets

On the development PC, release build. Nothing may allocate in a steady frame.

| | At most | Measured |
|---|---|---|
| First style of 2,700 elements | 5 ms | 6.6–10.5 ms, over budget |
| Restyle one element after a variable changed | 10 µs | 12 µs, over budget |
| First layout of 2,700 elements, text already shaped | 5 ms | 3.3–5.2 ms |
| Relayout after one small change | 100 µs | 3–9 µs |

## Known gaps

What the kit allows but the engine does differently:

- Tilted planes that cross each other aren't cut. Glass (`backdrop-filter`) deep inside a tilted element only sees that element.
- Text runs left to right only. Dragging the mouse selects text in fields only, and selected text can't be dragged to another place.
- No screen reader support (UI Automation), no touch panning, no `beforeinput`.
- Radial gradients with two different centres are approximated.
- Colour fonts work in the format Windows ships (COLR); bitmap and SVG fonts don't.

## Conventions

- Blood 0.0.27, pinned. `. toolchain/env.sh` sets it up in Git Bash. `blood guide` explains the language, `blood map --sig 'dom.*'` lists the shared types.
- Names say what things are. A comment explains a reason, a unit or a trap, not what the next line does.
- Input from a UI is never trusted: any style sheet, path or tree must give some result, without a trap or an endless loop.
