declare module "ui" {
  /**
   * Draw on a canvas: `<canvas {@attach paint((g, t, w, h) => { ... })}></canvas>`.
   * `draw` runs on every frame. `g` is the 2D canvas API, already scaled for the display and cleared. `t` is the time in
   * seconds since the canvas appeared, `w` and `h` its size in CSS pixels.
   *
   * Read whatever you like inside `draw`: it always sees current values, and nothing restarts when they change.
   *
   * A drawing that stays the same for a second rests. It goes on at once when something reactive that it reads changes, and
   * otherwise within a tenth of a second, because `draw` still runs ten times a second to see. So let everything depend on
   * `t`, never on how often `draw` runs. If you know when it moves, pass `() => boolean` as second argument: it's drawn on
   * every frame while that returns true, and else only when something reactive that it reads changes.
   */
  export function paint(draw: (g: CanvasRenderingContext2D, t: number, w: number, h: number) => void, running?: () => boolean): (canvas: HTMLCanvasElement) => void;
  /** Show the native text for a number, in the user's language: 1234.5 becomes "1,234.5" or "1 234,5". */
  export function formatNumber(value: number, options?: { decimals?: number; compact?: boolean; percent?: boolean }): string;
  /** True on macOS, where shortcuts use Cmd: `if ((isMac ? e.metaKey : e.ctrlKey) && e.key === "f") ...`, shown as "⌘F" instead of "Ctrl+F". */
  export const isMac: boolean;
  /** True when the user asked the system for less motion. Reactive. */
  export const reducedMotion: { readonly current: boolean };
  /** "light" or "dark", from the system. Reactive. `@media (prefers-color-scheme: dark)` works too. */
  export const colorScheme: { readonly current: "light" | "dark" };
}
declare module "*.svg" { const url: string; export default url }
declare module "*.png" { const url: string; export default url }
declare module "*.jpg" { const url: string; export default url }
declare module "*.webp" { const url: string; export default url }
