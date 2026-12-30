# Writing a UI for this app

You write **Svelte 5 components with TypeScript and modern CSS**. They are compiled to a native GPU scene: there is no browser, no DOM and no JavaScript engine underneath. Write what you already know; this page lists only the differences. Anything unsupported is a compile error with a fix hint. Nothing is ever silently ignored, so if `check` passes, everything you wrote takes effect.

## The app gives you data and commands
`import { app } from "host"`. Read `host.d.ts` for the exact types. Everything on `app` is live: use it directly in markup and `$derived`, and it updates by itself. Call its methods to act. Never copy app data into your own `$state`.
`$state` is only for view state (selected tab, search text, open panels). It survives when the UI is reloaded.

## What is available
- **Svelte 5 runes**: `$state`, `$derived`, `$derived.by`, `$effect`, `$props`, `$bindable`; `{#if}`, `{#each items as x (x.id)}`, `{#key}`, `{#snippet}`/`{@render}`, `bind:value`, `bind:clientWidth`, `style:--x={v}`, `class={{ on: cond }}`, `<svelte:window onkeydown>`; components in sibling `.svelte` files.
- **Motion**: CSS `transition`, `@keyframes`, `linear()`, `cubic-bezier()`; `transition:`/`in:`/`out:` with `svelte/transition`; `animate:flip` with `svelte/animate`; `Tween` and `Spring` from `svelte/motion`. Animate anything, including `width`, `box-shadow`, `filter` and gradients through `@property`: the engine evaluates animations itself, so there is no "compositor-only" rule to follow here.
- **CSS**: flex, grid, absolute/fixed/sticky, gradients (linear, radial, conic, repeating), multiple shadows, `filter`, `backdrop-filter`, `mix-blend-mode`, `clip-path`, `mask`, 3D transforms, `color-mix()`, `oklch()`, `calc()`, `clamp()`, custom properties, nesting, `:has()`, `::before`/`::after`, `@media`, `@container`.
- **SVG** inline, for icons and charts.
- **Custom drawing**: `import { paint } from "ui"` then `<canvas {@attach paint((g, t, w, h) => { ... })}></canvas>`. `g` is the 2D canvas API, called every frame.

## What does not exist
`document`, `window`, `querySelector`, `bind:this`, `{@html}`, `requestAnimationFrame`, `fetch`, `localStorage`, `<table>` (use grid), floats, regular expressions, classes, `any`, remote URLs and web fonts. Installed fonts you can rely on: the system UI font, a serif, and a monospace (`system-ui`, `Georgia`, `Consolas, Menlo, monospace`).

## Your loop
```
node kit.mjs check App.svelte
node kit.mjs shot App.svelte --out shot.png                                          look at it
node kit.mjs shot App.svelte --do "click .play" --at 0,60,120,240,400 --out play.png  a film strip: judge motion frame by frame
node kit.mjs shot App.svelte --settle 0 --at 0,100,200,400,700 --out open.png         the opening animation
node kit.mjs explain App.svelte ".sidebar"                                           why it has this size, position, visibility and style
```
Run `node kit.mjs` alone for every option. `shot` also reports runtime errors and text that overflows its box.
The window is a desktop app, 1200x800, resizable down to 900x600: check both sizes.
