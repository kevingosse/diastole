export interface Track {
  id: string;
  title: string;
  artist: string;
  album: string;
  year: number;
  genre: string;
  durationSec: number;
  /** 0-360, a hue that suits the artwork */
  hue: number;
  liked: boolean;
  plays: number;
}

export interface Playlist {
  id: string;
  name: string;
  description: string;
  hue: number;
  trackIds: string[];
}

/** The running app: a music player. */
export interface App {
  readonly tracks: Track[];
  readonly playlists: Playlist[];
  /** Upcoming track ids, next first. */
  readonly queue: string[];
  readonly currentId: string | null;
  readonly playing: boolean;
  readonly positionSec: number;
  /** 0..1 */
  readonly volume: number;
  readonly shuffle: boolean;
  readonly repeat: "off" | "all" | "one";
  /** 48 magnitudes 0..1, low to high frequency, refreshed every frame while playing. */
  readonly spectrum: Float32Array;
  /** Without an id: resume. */
  play(id?: string): void;
  pause(): void;
  next(): void;
  previous(): void;
  seek(sec: number): void;
  setVolume(v: number): void;
  setShuffle(on: boolean): void;
  cycleRepeat(): void;
  toggleLike(id: string): void;
  enqueue(id: string): void;
  removeFromQueue(index: number): void;
  moveInQueue(from: number, to: number): void;
}
