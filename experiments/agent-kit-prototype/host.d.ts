declare module "host" {
  export interface Track { id: string; title: string; artist: string; album: string; year: number; genre: string; durationSec: number; /** 0-360, a hue that suits the artwork */ hue: number; liked: boolean; plays: number }
  export interface Playlist { id: string; name: string; description: string; hue: number; trackIds: string[] }
  /** The running app. Everything readonly is live: the UI updates when the app changes it. */
  export interface App {
    readonly tracks: Track[];
    readonly playlists: Playlist[];
    /** upcoming track ids, next first */
    readonly queue: string[];
    readonly currentId: string | null;
    readonly playing: boolean;
    readonly positionSec: number;
    readonly volume: number;
    readonly shuffle: boolean;
    readonly repeat: "off" | "all" | "one";
    /** 48 magnitudes 0..1, low to high frequency, refreshed every frame while playing. Read it inside paint(). */
    readonly spectrum: Float32Array;
    play(id?: string): void; pause(): void; next(): void; previous(): void;
    seek(sec: number): void; setVolume(v: number): void; setShuffle(on: boolean): void; cycleRepeat(): void;
    toggleLike(id: string): void; enqueue(id: string): void; removeFromQueue(index: number): void; moveInQueue(from: number, to: number): void;
  }
  export const app: App;
}
declare module "ui" {
  /** Draw on a canvas every frame: <canvas {@attach paint((g, t, w, h) => ...)}></canvas>. g is a CanvasRenderingContext2D already scaled for the display, t is seconds, w and h are CSS pixels. */
  export function paint(draw: (g: CanvasRenderingContext2D, t: number, w: number, h: number) => void): (canvas: HTMLCanvasElement) => void;
  /** Smoothly scroll the element with this id into view. */
  export function scrollIntoView(id: string): void;
}
