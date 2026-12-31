// Elements and attributes a Diastole UI may use. svelte2tsx turns markup into calls of svelteHTML.createElement,
// so an attribute that isn't listed here is a type error, not something silently ignored.

type Handler<E extends Event, T extends EventTarget> = ((event: Omit<E, "currentTarget"> & { readonly currentTarget: T }) => unknown) | null | undefined | false;
type ClassValue = string | number | boolean | null | undefined | ClassValue[] | { [name: string]: unknown };
type NumberLike = number | `${number}`;
type Truthy = boolean | "true" | "false" | null | undefined;

interface Events<T extends EventTarget> {
  onclick?: Handler<PointerEvent, T>; ondblclick?: Handler<MouseEvent, T>; oncontextmenu?: Handler<PointerEvent, T>; onauxclick?: Handler<PointerEvent, T>;
  onpointerdown?: Handler<PointerEvent, T>; onpointermove?: Handler<PointerEvent, T>; onpointerup?: Handler<PointerEvent, T>; onpointercancel?: Handler<PointerEvent, T>;
  onpointerenter?: Handler<PointerEvent, T>; onpointerleave?: Handler<PointerEvent, T>; onpointerover?: Handler<PointerEvent, T>; onpointerout?: Handler<PointerEvent, T>;
  ongotpointercapture?: Handler<PointerEvent, T>; onlostpointercapture?: Handler<PointerEvent, T>;
  onmousedown?: Handler<MouseEvent, T>; onmousemove?: Handler<MouseEvent, T>; onmouseup?: Handler<MouseEvent, T>;
  onmouseenter?: Handler<MouseEvent, T>; onmouseleave?: Handler<MouseEvent, T>; onmouseover?: Handler<MouseEvent, T>; onmouseout?: Handler<MouseEvent, T>;
  onwheel?: Handler<WheelEvent, T>; onscroll?: Handler<Event, T>; onscrollend?: Handler<Event, T>;
  onkeydown?: Handler<KeyboardEvent, T>; onkeyup?: Handler<KeyboardEvent, T>;
  onfocus?: Handler<FocusEvent, T>; onblur?: Handler<FocusEvent, T>; onfocusin?: Handler<FocusEvent, T>; onfocusout?: Handler<FocusEvent, T>;
  oninput?: Handler<InputEvent, T>; onchange?: Handler<Event, T>; onbeforeinput?: Handler<InputEvent, T>; onsubmit?: Handler<SubmitEvent, T>;
  onanimationstart?: Handler<AnimationEvent, T>; onanimationend?: Handler<AnimationEvent, T>; onanimationiteration?: Handler<AnimationEvent, T>;
  ontransitionstart?: Handler<TransitionEvent, T>; ontransitionend?: Handler<TransitionEvent, T>;
  onintrostart?: Handler<Event, T>; onintroend?: Handler<Event, T>; onoutrostart?: Handler<Event, T>; onoutroend?: Handler<Event, T>;
}

interface Common<T extends EventTarget> extends Events<T> {
  class?: ClassValue; style?: string | null; id?: string | null; title?: string | null; lang?: string; dir?: "ltr" | "rtl" | "auto";
  tabindex?: NumberLike; hidden?: boolean | null; inert?: boolean; role?: string | null; autofocus?: boolean; draggable?: boolean | "true" | "false";
  contenteditable?: never;
  "bind:this"?: T | null | undefined;
  "bind:clientWidth"?: number; "bind:clientHeight"?: number; "bind:offsetWidth"?: number; "bind:offsetHeight"?: number;
  "bind:contentRect"?: { readonly width: number; readonly height: number } | undefined;
  "bind:scrollTop"?: number; "bind:scrollLeft"?: number;
  /** `{@attach fn}`: runs when the element appears; return a function to clean up. */
  [attach: symbol]: ((element: T) => void | (() => void)) | false | null | undefined;
  [aria: `aria-${string}`]: string | number | boolean | null | undefined;
  [data: `data-${string}`]: unknown;
}

interface Button extends Common<HTMLButtonElement> { type?: "button" | "submit" | "reset"; disabled?: boolean | null; name?: string; value?: string }
interface Input extends Common<HTMLInputElement> {
  type?: "text" | "search" | "password" | "email" | "url" | "tel" | "number" | "range" | "checkbox" | "radio";
  value?: string | number | null; "bind:value"?: any; checked?: boolean | null; "bind:checked"?: boolean | null | undefined; "bind:group"?: any; indeterminate?: boolean; "bind:indeterminate"?: boolean;
  placeholder?: string | null; disabled?: boolean | null; readonly?: boolean | null; required?: boolean; name?: string; min?: NumberLike; max?: NumberLike; step?: NumberLike | "any";
  minlength?: NumberLike; maxlength?: NumberLike; size?: NumberLike; spellcheck?: boolean | "true" | "false"; autocomplete?: string; inputmode?: string; enterkeyhint?: string; pattern?: string;
}
interface TextArea extends Common<HTMLTextAreaElement> { value?: string | null; "bind:value"?: string | null | undefined; placeholder?: string | null; disabled?: boolean | null; readonly?: boolean | null; rows?: NumberLike; cols?: NumberLike; maxlength?: NumberLike; name?: string; spellcheck?: boolean | "true" | "false"; wrap?: string }
interface Select extends Common<HTMLSelectElement> { value?: any; "bind:value"?: any; disabled?: boolean | null; name?: string; multiple?: false }

type Svg = {
  [name in "x" | "y" | "x1" | "y1" | "x2" | "y2" | "cx" | "cy" | "r" | "rx" | "ry" | "fx" | "fy" | "fr" | "dx" | "dy" | "width" | "height" | "opacity" | "fill-opacity" | "stroke-opacity" | "stop-opacity" | "stroke-width"
    | "stroke-dashoffset" | "stroke-miterlimit" | "pathLength" | "font-size" | "font-weight" | "letter-spacing" | "offset" | "rotate" | "textLength" | "startOffset"]?: number | string | null
} & {
  viewBox?: string; preserveAspectRatio?: string; xmlns?: string; d?: string | null; points?: string; transform?: string | null; href?: string; "xlink:href"?: string;
  fill?: string | null; stroke?: string | null; color?: string; "fill-rule"?: "nonzero" | "evenodd"; "clip-rule"?: "nonzero" | "evenodd"; "stroke-linecap"?: "butt" | "round" | "square"; "stroke-linejoin"?: "miter" | "round" | "bevel";
  "stroke-dasharray"?: string | number | null; "vector-effect"?: "none" | "non-scaling-stroke"; "paint-order"?: string; "clip-path"?: string; "clipPathUnits"?: string; mask?: string; maskUnits?: string;
  "stop-color"?: string; "text-anchor"?: "start" | "middle" | "end"; "dominant-baseline"?: string; "font-family"?: string; "font-style"?: string; gradientUnits?: "userSpaceOnUse" | "objectBoundingBox"; gradientTransform?: string; spreadMethod?: "pad" | "reflect" | "repeat";
  patternUnits?: "userSpaceOnUse" | "objectBoundingBox"; patternTransform?: string; patternContentUnits?: string; "shape-rendering"?: string; "pointer-events"?: string; visibility?: string; display?: string; cursor?: string; "mix-blend-mode"?: string; focusable?: string | boolean;
} & Common<SVGElement>;

type HtmlTag = "div" | "span" | "p" | "h1" | "h2" | "h3" | "h4" | "h5" | "h6" | "section" | "article" | "aside" | "header" | "footer" | "nav" | "main" | "figure" | "figcaption" | "strong" | "em" | "b" | "i" | "u" | "s"
  | "small" | "code" | "pre" | "kbd" | "samp" | "var" | "mark" | "sub" | "sup" | "br" | "hr" | "wbr" | "abbr" | "address" | "blockquote" | "cite" | "dfn" | "del" | "ins" | "ul" | "li" | "dl" | "dt" | "dd" | "legend" | "hgroup" | "search" | "menu";
type SvgTag = "g" | "path" | "circle" | "ellipse" | "rect" | "line" | "polyline" | "polygon" | "text" | "tspan" | "textPath" | "defs" | "linearGradient" | "radialGradient" | "stop" | "clipPath" | "mask" | "use" | "symbol" | "pattern" | "desc" | "title";

interface ElementMap extends Record<HtmlTag, HTMLElement>, Record<SvgTag | "svg", SVGElement> {
  button: HTMLButtonElement; input: HTMLInputElement; textarea: HTMLTextAreaElement; select: HTMLSelectElement; img: HTMLImageElement; canvas: HTMLCanvasElement;
  a: HTMLElement; label: HTMLElement; form: HTMLElement; fieldset: HTMLElement; ol: HTMLElement; option: HTMLElement; optgroup: HTMLElement; output: HTMLElement; time: HTMLElement; dialog: HTMLElement; data: HTMLElement;
}

declare namespace svelteHTML {
  type HTMLProps<_Property extends string, _Override> = Record<string, never>;
  interface IntrinsicElements extends Record<HtmlTag, Common<HTMLElement>>, Record<SvgTag | "svg", Svg> {
    a: Common<HTMLElement> & { href?: string | null; target?: string; rel?: string };
    button: Button; input: Input; textarea: TextArea; select: Select;
    option: Common<HTMLElement> & { value?: any; selected?: boolean; disabled?: boolean; label?: string };
    optgroup: Common<HTMLElement> & { label?: string; disabled?: boolean };
    label: Common<HTMLElement> & { for?: string | null }; form: Common<HTMLElement> & { novalidate?: boolean }; fieldset: Common<HTMLElement> & { disabled?: boolean };
    ol: Common<HTMLElement> & { start?: NumberLike; reversed?: boolean };
    img: Common<HTMLImageElement> & { src?: string | null; alt?: string | null; width?: NumberLike; height?: NumberLike; decoding?: string; loading?: string };
    canvas: Common<HTMLCanvasElement>;
    output: Common<HTMLElement> & { for?: string }; time: Common<HTMLElement> & { datetime?: string }; data: Common<HTMLElement> & { value?: string };
    dialog: Common<HTMLElement> & { open?: boolean };
    "svelte:window": Pick<Events<EventTarget>, "onkeydown" | "onkeyup" | "onpointerdown" | "onpointermove" | "onpointerup" | "onpointercancel" | "onclick" | "onwheel" | "onfocus" | "onblur" | "onmousemove" | "onmouseup" | "onmousedown">
      & { onresize?: Handler<UIEvent, EventTarget>; "bind:innerWidth"?: number; "bind:innerHeight"?: number; "bind:devicePixelRatio"?: number };
    "svelte:element": Common<HTMLElement> & { this?: keyof ElementMap; [name: string]: unknown };
    "svelte:options": { [name: string]: unknown };
    "svelte:boundary": { onerror?: (error: unknown, reset: () => void) => void; failed?: import("svelte").Snippet<[error: unknown, reset: () => void]>; pending?: import("svelte").Snippet };
    slot: never;
  }
  function mapElementTag<K extends keyof ElementMap>(tag: K): ElementMap[K];
  function mapElementTag(tag: unknown): HTMLElement;
  function createElement<K extends keyof IntrinsicElements>(element: K | null | undefined, attributes: IntrinsicElements[K]): K extends keyof ElementMap ? ElementMap[K] : HTMLElement;
  function createElement<K extends keyof IntrinsicElements, T>(element: K | null | undefined, enhancers: T, attributes: IntrinsicElements[K] & T): K extends keyof ElementMap ? ElementMap[K] : HTMLElement;
}
