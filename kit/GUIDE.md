# Writing a UI for a running app

You write **Svelte 5 with TypeScript and modern CSS**. `diastole push` puts it in the app while it runs: the app doesn't restart, and what the user was doing (open panels, search text, scroll positions) carries over. If your UI crashes, hangs or shows nothing, the previous one comes back by itself, and `diastole log` says why. So experiment freely.

It isn't a web page. There is no browser around it, and a small part of the web platform is missing on purpose. Everything unsupported is an error with a fix; nothing is silently ignored.

## The loop

```
diastole pull                                          the app's types and data, and the sources of the UI it runs now
diastole check                                         every mistake at once, with fixes
diastole shot                                          writes shot.png: look at it, every time
diastole shot --do "click .play" --at 0,60,120,240,400 a film strip: judge motion frame by frame
diastole shot --settle 0 --at 0,100,200,400,700        the opening animation
diastole explain ".sidebar"                            why it has this size, place, visibility and style
diastole push                                          into the running app
diastole perf                                          what it costs there: frame rate, CPU and memory
```

`shot` runs your UI on a clock it controls, so a frame "at 120 ms" is always the same frame. Without `--at`, the picture shows the result of the last action, when all motion is over. It also reports what each click really hit, commands your UI called, errors, clipped or collapsed boxes, low contrast and slow drawing. `diastole` alone lists all options. Check your UI at a small window size too: `--size 900x600`. `--scale 2` shows fine details, as a high-resolution screen does. `--dark`, `--light` and `--reduced-motion` show it with other settings of the user, and `--do "hold .card .lane"` the middle of a drag.

## The app's data and commands

```svelte
<script lang="ts">
  import { app, type Track } from "host";
  let search = $state("");
  const found = $derived(app.tracks.filter((t) => t.title.toLowerCase().includes(search.toLowerCase())));
</script>

<input bind:value={search} placeholder="Search" />
{#each found as track (track.id)}
  <button onclick={() => app.play(track.id)}>{track.title}</button>
{/each}
```

- Everything on `app` is live and read-only. Use it directly in markup, `$derived` and `$effect`. Don't copy it into `$state`.
- Change things by calling the app's commands. The data then changes by itself, usually within a frame.
- `Float32Array` members are streams: read them inside `paint`, they don't trigger updates. For a number or a total from one, set a `$state` in `paint`, or with `setInterval` in an `$effect`.
- `$state` is for the view only: the selected tab, search text, open panels. It survives a push when the variable keeps its name and kind of value, in components and in `.svelte.ts` files.

## What you have

- **Svelte 5**: all runes, `{#if}` `{#each}` `{#key}` `{#snippet}`, `bind:value`, `bind:clientWidth`, `bind:scrollTop`, `bind:this`, `class={{ on: open }}`, `style:--x={v}`, `{@attach}`, `<svelte:window onkeydown={...} bind:innerWidth={w} />`, components in other `.svelte` files, helpers in `.ts`, shared state in `.svelte.ts` (`export const view = $state({ ... })`, then `import { view } from "./view.svelte"`).
- **Motion**: CSS `transition` and `@keyframes` with `linear()` and `cubic-bezier()`; `transition:` `in:` `out:` from `svelte/transition`; `animate:flip`; `Tween` and `Spring` from `svelte/motion`; `@starting-style`; animated `@property` variables. Leave `transition` away from what changes on every frame, like a playing position: it starts over each time and stays behind.
- **CSS**: flex, grid with areas and `minmax()`, absolute, fixed, sticky, gradients of every kind, layered shadows, `filter`, `backdrop-filter`, blend modes, `clip-path`, `mask`, 3D transforms, `color-mix()`, `oklch()`, `calc()` with trigonometry, nesting, `:has()`, `::before` and `::after`, `@media`, `@container`.
- **SVG** in the markup, for icons and charts. Images: `import art from "./art.png"`, then `<img src={art} alt="">`.
- **Drawing**: a canvas with the 2D API, redrawn every frame.

```svelte
<script lang="ts">
  import { app } from "host";
  import { paint } from "ui";
</script>
<canvas {@attach paint((g, t, w, h) => {
  g.fillStyle = "oklch(0.8 0.15 80)";
  app.spectrum.forEach((v, i) => g.fillRect(i * 8, h - v * h, 6, v * h));
}, () => app.playing)}></canvas>
```

`t` is in seconds, `w` and `h` in CSS pixels, and the canvas is already cleared and scaled. Whatever you read inside is always current, and nothing restarts when it changes. The second argument is optional: the canvas is drawn on every frame while that returns true, and otherwise only when something reactive that you read inside changes, or its size. Without it, a canvas that stays the same for a second rests, and looks ten times a second whether it would be different by now. So let motion depend on `t`, never on how often the function runs.

- Also in `"ui"`: `formatNumber(1234.5)`, `isMac`, `reducedMotion.current`, `colorScheme.current`.

## What's different

| Not here | Instead |
|---|---|
| `document`, `window`, `querySelector`, `classList` | state and markup; `bind:this` for `focus()`, `scrollTo()`, `getBoundingClientRect()` |
| `offsetTop`, `offsetLeft`, `scroll-padding` | `getBoundingClientRect()`, `scrollIntoView({ block: "center" })` |
| `requestAnimationFrame`, `element.animate()` | CSS, `Tween`, `Spring`, or `paint` |
| `fetch`, `localStorage`, remote images, web fonts | the app's data and commands; imported files; `system-ui`, `Georgia`, `Consolas, Menlo, monospace` |
| `<table>`, floats | grid |
| `<input type="date">`, `color`, `file` | a text field, or a picker of your own from buttons |
| `use:action`, `{@html}`, `on:click` | `{@attach fn}`, markup, `onclick` |

The page is a full window, without scrolling: give the areas that should scroll `overflow: auto` and a bounded size (in flex and grid, that takes `min-height: 0`). `box-sizing` is `border-box` everywhere. Text can't be selected unless you say `user-select: text`.

## Good to know

- **Motion is cheap when it's `transform`, `translate`, `scale`, `rotate`, `opacity` or `color`.** Animating `width` or `height` moves everything around it: fine for one panel, not for a long list. A large `backdrop-filter` or `blur()` over moving content is the most expensive thing you can do.
- **Nothing should draw when nothing changes.** Avoid endless animations on things nobody looks at. Tell `paint` when a canvas moves, if you know.
- **Lists**: key every `{#each}`, so that rows move instead of being rewritten.
- **The same UI runs on Windows and macOS.** `system-ui` is a different font on each, so leave texts some room, and end every other `font-family` with `system-ui`, `serif` or `monospace`. Shortcuts use Cmd on macOS: `(isMac ? e.metaKey : e.ctrlKey) && e.key === "f"`.
- Keys typed into a field also reach `<svelte:window onkeydown>`, unless the field has `onkeydown={(e) => e.stopPropagation()}`.
- Normally the window has the system's title bar, and you don't draw one. If the app leaves it to the UI, its types say so and have commands to close and minimize. Then `app-region: drag` makes an element move the window, and buttons on it need `app-region: no-drag`.
- Pointer drags: `onpointerdown={(e) => e.currentTarget.setPointerCapture(e.pointerId)}`, then `onpointermove`. Buttons inside still get their clicks.
- `title` shows the system's tooltip when the pointer rests, but not in pictures. On SVG elements it's `<title>text</title>`, first inside.
- `aria-label` on icon buttons also makes them easy to target: `--do 'click "Next song"'`.
- Respect `@media (prefers-reduced-motion: reduce)`.

