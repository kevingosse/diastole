// The small part of the browser's vocabulary that exists in a Diastole UI.
// There is no document and no window. Elements are handles: they can be measured, focused and scrolled.

interface EventTarget {}
interface Node extends EventTarget {}

interface DOMRect {
  readonly x: number; readonly y: number; readonly width: number; readonly height: number;
  readonly top: number; readonly right: number; readonly bottom: number; readonly left: number;
}
interface ScrollToOptions { top?: number; left?: number; behavior?: "auto" | "instant" | "smooth" }
interface ScrollIntoViewOptions { block?: "start" | "center" | "end" | "nearest"; inline?: "start" | "center" | "end" | "nearest"; behavior?: "auto" | "instant" | "smooth" }

/** What `bind:this`, `{@attach}` and `event.currentTarget` give you. */
interface Element extends Node {
  readonly clientWidth: number;
  readonly clientHeight: number;
  readonly scrollWidth: number;
  readonly scrollHeight: number;
  scrollTop: number;
  scrollLeft: number;
  /** Position and size in the window, in CSS pixels, transforms included. */
  getBoundingClientRect(): DOMRect;
  scrollTo(options: ScrollToOptions): void;
  scrollTo(x: number, y: number): void;
  scrollBy(options: ScrollToOptions): void;
  scrollIntoView(options?: ScrollIntoViewOptions | boolean): void;
  /** Keep receiving pointer events while dragging outside the element. */
  setPointerCapture(pointerId: number): void;
  releasePointerCapture(pointerId: number): void;
  hasPointerCapture(pointerId: number): boolean;
  /** True for the element itself and everything inside it. */
  contains(other: Node | null): boolean;
}
interface HTMLElement extends Element {
  readonly offsetWidth: number;
  readonly offsetHeight: number;
  focus(options?: { preventScroll?: boolean }): void;
  blur(): void;
}
interface SVGElement extends Element {}
interface HTMLInputElement extends HTMLElement { value: string; checked: boolean; readonly valueAsNumber: number; select(): void; setSelectionRange(start: number, end: number): void; readonly selectionStart: number | null; readonly selectionEnd: number | null }
interface HTMLTextAreaElement extends HTMLElement { value: string; select(): void; setSelectionRange(start: number, end: number): void; readonly selectionStart: number | null; readonly selectionEnd: number | null }
interface HTMLSelectElement extends HTMLElement { value: string; selectedIndex: number }
interface HTMLButtonElement extends HTMLElement {}
interface HTMLImageElement extends HTMLElement { readonly naturalWidth: number; readonly naturalHeight: number }
interface HTMLCanvasElement extends HTMLElement {}

interface Event {
  readonly type: string;
  readonly target: EventTarget | null;
  readonly currentTarget: EventTarget | null;
  readonly timeStamp: number;
  readonly defaultPrevented: boolean;
  preventDefault(): void;
  stopPropagation(): void;
}
interface UIEvent extends Event {}
interface ModifierKeys { readonly ctrlKey: boolean; readonly shiftKey: boolean; readonly altKey: boolean; /** Cmd on macOS, the Windows key on Windows. */ readonly metaKey: boolean }
interface MouseEvent extends UIEvent, ModifierKeys {
  /** Position in the window. */
  readonly clientX: number; readonly clientY: number;
  /** Position inside the element that was hit. */
  readonly offsetX: number; readonly offsetY: number;
  readonly movementX: number; readonly movementY: number;
  /** 0 left, 1 middle, 2 right. */
  readonly button: number; readonly buttons: number;
  /** 2 for a double click. */
  readonly detail: number;
  readonly relatedTarget: EventTarget | null;
}
interface PointerEvent extends MouseEvent { readonly pointerId: number; readonly pointerType: string; readonly pressure: number; readonly isPrimary: boolean }
interface WheelEvent extends MouseEvent { readonly deltaX: number; readonly deltaY: number; readonly deltaMode: number }
interface KeyboardEvent extends UIEvent, ModifierKeys { readonly key: string; readonly code: string; readonly repeat: boolean; readonly isComposing: boolean }
interface FocusEvent extends UIEvent { readonly relatedTarget: EventTarget | null }
interface InputEvent extends UIEvent { readonly data: string | null; readonly inputType: string }
interface SubmitEvent extends Event {}
interface AnimationEvent extends Event { readonly animationName: string; readonly elapsedTime: number }
interface TransitionEvent extends Event { readonly propertyName: string; readonly elapsedTime: number }

interface CanvasGradient { addColorStop(offset: number, color: string): void }
interface TextMetrics { readonly width: number; readonly actualBoundingBoxAscent: number; readonly actualBoundingBoxDescent: number; readonly fontBoundingBoxAscent: number; readonly fontBoundingBoxDescent: number }
type CanvasFillRule = "nonzero" | "evenodd";
declare class Path2D {
  constructor(path?: string | Path2D);
  addPath(path: Path2D): void;
  moveTo(x: number, y: number): void; lineTo(x: number, y: number): void; closePath(): void;
  quadraticCurveTo(cx: number, cy: number, x: number, y: number): void;
  bezierCurveTo(ax: number, ay: number, bx: number, by: number, x: number, y: number): void;
  arc(x: number, y: number, radius: number, start: number, end: number, counterclockwise?: boolean): void;
  arcTo(ax: number, ay: number, bx: number, by: number, radius: number): void;
  ellipse(x: number, y: number, rx: number, ry: number, rotation: number, start: number, end: number, counterclockwise?: boolean): void;
  rect(x: number, y: number, w: number, h: number): void;
  roundRect(x: number, y: number, w: number, h: number, radii?: number | number[]): void;
}
/** What `paint` gives you: the 2D canvas API without pixel access and images. */
interface CanvasRenderingContext2D extends Omit<Path2D, "addPath"> {
  save(): void; restore(): void;
  translate(x: number, y: number): void; rotate(angle: number): void; scale(x: number, y: number): void;
  transform(a: number, b: number, c: number, d: number, e: number, f: number): void;
  setTransform(a: number, b: number, c: number, d: number, e: number, f: number): void;
  resetTransform(): void;
  globalAlpha: number;
  globalCompositeOperation: "source-over" | "lighter" | "multiply" | "screen" | "overlay" | "darken" | "lighten" | "color-dodge" | "color-burn" | "hard-light" | "soft-light" | "difference" | "exclusion" | "destination-out";
  fillStyle: string | CanvasGradient; strokeStyle: string | CanvasGradient;
  lineWidth: number; lineCap: "butt" | "round" | "square"; lineJoin: "miter" | "round" | "bevel"; miterLimit: number;
  setLineDash(segments: number[]): void; lineDashOffset: number;
  shadowBlur: number; shadowColor: string; shadowOffsetX: number; shadowOffsetY: number;
  createLinearGradient(x0: number, y0: number, x1: number, y1: number): CanvasGradient;
  createRadialGradient(x0: number, y0: number, r0: number, x1: number, y1: number, r1: number): CanvasGradient;
  createConicGradient(start: number, x: number, y: number): CanvasGradient;
  beginPath(): void;
  fill(rule?: CanvasFillRule): void; fill(path: Path2D, rule?: CanvasFillRule): void;
  stroke(path?: Path2D): void;
  clip(rule?: CanvasFillRule): void; clip(path: Path2D, rule?: CanvasFillRule): void;
  clearRect(x: number, y: number, w: number, h: number): void;
  fillRect(x: number, y: number, w: number, h: number): void;
  strokeRect(x: number, y: number, w: number, h: number): void;
  font: string; textAlign: "left" | "right" | "center" | "start" | "end"; textBaseline: "top" | "middle" | "alphabetic" | "bottom" | "hanging"; letterSpacing: string;
  fillText(text: string, x: number, y: number, maxWidth?: number): void;
  strokeText(text: string, x: number, y: number, maxWidth?: number): void;
  measureText(text: string): TextMetrics;
}

declare const console: { log(...data: unknown[]): void; info(...data: unknown[]): void; warn(...data: unknown[]): void; error(...data: unknown[]): void; debug(...data: unknown[]): void };
declare const performance: { now(): number };
declare function setTimeout(callback: () => void, ms?: number): number;
declare function clearTimeout(id: number | undefined): void;
declare function setInterval(callback: () => void, ms?: number): number;
declare function clearInterval(id: number | undefined): void;
declare function queueMicrotask(callback: () => void): void;
declare function structuredClone<T>(value: T): T;
