// Views over the host's data, and the app's own navigation state. The host stays the owner of the music.
import { computed, LayoutAnimation, signal } from "nsh";
import { app, type Track } from "./host";

export const byId = computed(() => new Map(app.tracks().map((t) => [t.id, t] as const)));
export const track = (id: string | null) => (id ? byId().get(id) : undefined);
const currentId = computed(() => app.currentId());
export const current = computed(() => track(currentId()));

export interface Album { name: string; artist: string; year: number; genre: string; hue: number; ids: string[]; duration: number }
export const albums = computed(() => {
  const map = new Map<string, Album>();
  for (const t of app.tracks()) {
    const album = map.get(t.album);
    if (album) { album.ids.push(t.id); album.duration += t.durationSec; }
    else map.set(t.album, { name: t.album, artist: t.artist, year: t.year, genre: t.genre, hue: t.hue, ids: [t.id], duration: t.durationSec });
  }
  return [...map.values()];
});

export type Place = { kind: "all" } | { kind: "albums" } | { kind: "liked" } | { kind: "playlist"; id: string } | { kind: "album"; name: string };
export const place = signal<Place>({ kind: "all" });
export const placeKey = (p: Place) => (p.kind === "playlist" ? `playlist:${p.id}` : p.kind === "album" ? `album:${p.name}` : p.kind);
/** The sidebar entry a place belongs to. */
export const navKey = (p: Place) => (p.kind === "album" ? "albums" : placeKey(p));
export const go = (p: Place) => { if (placeKey(p) !== placeKey(place())) place.set(p); };

export const filter = signal("");
export const placeTracks = (p: Place): Track[] => {
  switch (p.kind) {
    case "all": case "albums": return app.tracks();
    case "liked": return app.tracks().filter((t) => t.liked);
    case "playlist": return (app.playlists().find((l) => l.id === p.id)?.trackIds ?? []).flatMap((id) => track(id) ?? []);
    case "album": return app.tracks().filter((t) => t.album === p.name);
  }
};
export const matches = (t: Track, q: string) => !q || `${t.title} ${t.artist} ${t.album} ${t.genre}`.toLowerCase().includes(q);

/** The relief fills the window. */
export const immersive = signal(false);
export function toggleImmersive() {
  LayoutAnimation.configureNext({
    duration: 520,
    create: { type: "easeOut", property: "opacity", duration: 320, delay: 160 },
    update: { type: "bezier", bezier: [0.22, 1, 0.36, 1] },
    delete: { type: "easeIn", property: "opacity", duration: 140 },
  });
  immersive.set(!immersive());
}

export const togglePlay = () => (app.playing() ? app.pause() : app.play());

/** Plays the first of `ids` and makes the rest the queue. */
export function playAll(ids: string[]) {
  const list = [...ids];
  if (app.shuffle()) for (let i = list.length - 1; i > 0; i--) { const j = Math.floor(Math.random() * (i + 1)); [list[i], list[j]] = [list[j]!, list[i]!]; }
  const [first, ...rest] = list;
  if (!first) return;
  for (let n = app.queue().length; n > 0; n--) app.removeFromQueue(0);
  rest.forEach((id) => app.enqueue(id));
  app.play(first);
}

export const clock = (sec: number) => { const s = Math.max(0, Math.floor(sec)); return `${Math.floor(s / 60)}:${String(s % 60).padStart(2, "0")}`; };
export const span = (sec: number) => { const m = Math.round(sec / 60); return m >= 60 ? `${Math.floor(m / 60)} h ${m % 60} min` : `${m} min`; };
/** A stable number in 0..1 for a name: seeds the drawn artwork. */
export const seedOf = (name: string) => { let h = 2166136261; for (let i = 0; i < name.length; i++) h = Math.imul(h ^ name.charCodeAt(i), 16777619); return ((h >>> 0) % 10007) / 10007; };
