// The library's sheets: a list of tracks (everything, liked, a playlist, an album) or the shelf of albums.
import { computed, createMotion, Scroll, signal, Text, View, type InputRef, type JSX } from "nsh";
import { Button, Input } from "nsh/base";
import { app } from "./host";
import { albums, clock, current, filter, go, matches, place, placeTracks, playAll, span, togglePlay, track, type Album, type Place } from "./store";
import { Cover } from "./Relief";
import { c, motion, quick, SANS, SERIF } from "./theme";
import { Heart, Icon, IconButton, PlayButton, Pulse, Tip } from "./ui";

const PAD = 28;
let field: InputRef | undefined;
export const focusFilter = () => field?.focus();

function Filter(props: { narrow?: boolean }) {
  const focused = signal(false);
  return (
    <View class="flex-row items-center" style={{ height: 34, width: props.narrow ? 132 : 176, borderRadius: 17, paddingLeft: 12, paddingRight: 4, gap: 8, backgroundColor: focused() ? c.bank() : c.shelf(), borderWidth: 1, borderColor: focused() ? c.brass() : c.rule(), ...quick }}>
      <Icon name="search" size={15} color={focused() ? c.brass() : c.dim()} />
      <Input
        ref={(r) => (field = r)}
        testID="filter"
        value={filter()}
        onChange={({ value }) => filter.set(value)}
        onFocus={() => focused.set(true)}
        onBlur={() => focused.set(false)}
        accessibilityLabel="Filter"
        placeholder="Filter"
        class="flex-1"
        style={{ height: 32, fontFamily: SANS, fontSize: 13, color: c.ink(), placeholderColor: c.faint() }}
      />
      <If when={filter()}><IconButton icon="close" label="Clear" size={24} iconSize={12} onPress={() => filter.set("")} /></If>
    </View>
  );
}

function Header(props: { title: string; detail: string; extent?: string; art?: JSX.Element; lead?: JSX.Element; children?: JSX.Element }) {
  return (
    <View class="flex-row items-end" style={{ height: 84, paddingHorizontal: PAD, paddingBottom: 12, gap: 14 }}>
      {props.lead}
      {props.art}
      <View class="flex-1 gap-0.5">
        <View class="flex-row items-baseline gap-3">
          <Text testID="place-title" role="header" style={{ fontFamily: SERIF, fontStyle: "italic", fontSize: 28, lineHeight: 34, letterSpacing: -0.2, flexShrink: 1, color: c.ink(), numberOfLines: 1 }}>{props.title}</Text>
          <If when={props.extent}><Text style={{ fontFamily: SANS, fontSize: 13, color: c.dim(), numberOfLines: 1 }}>{props.extent}</Text></If>
        </View>
        <Text testID="place-detail" style={{ fontFamily: SANS, fontSize: 13, color: c.dim(), numberOfLines: 1 }}>{props.detail}</Text>
      </View>
      {props.children}
    </View>
  );
}

const added = signal<string | null>(null);
function enqueue(id: string) {
  app.enqueue(id);
  added.set(id);
  setTimeout(() => { if (added() === id) added.set(null); }, 1100);
}

function TrackRow(props: { id: string; index: number; wide: boolean; art: boolean }) {
  const t = () => track(props.id)!;
  const active = computed(() => app.currentId() === props.id);
  const enter = createMotion({ enter: "fadeInUp", delay: Math.min(props.index, 12) * 22, duration: 380, easing: motion.out });
  return (
    <View style={enter.style}>
      <View
        testID={`track-${props.id}`}
        role="button"
        accessibilityLabel={`Play ${t().title} by ${t().artist}`}
        accessibilityState={{ selected: active() }}
        onPress={() => (active() ? togglePlay() : app.play(props.id))}
        class="group flex-row items-center"
        style={{ height: 46, marginHorizontal: PAD - 12, paddingHorizontal: 12, gap: 12, borderRadius: 5, backgroundColor: active() ? c.bank() : c.bank() + "00", ...quick }}
        hoverStyle={{ backgroundColor: active() ? c.shoal() : c.bank() + "aa" }}
        activeStyle={{ backgroundColor: c.shoal() }}
      >
        <View class="items-center justify-center" style={{ width: 22, height: 22 }}>
          <View class="absolute group-hover:opacity-0" style={quick}>
            <If when={active() && app.playing()} else={<Text style={{ fontFamily: SANS, fontSize: 13, color: active() ? c.mark() : c.faint(), fontVariant: ["tabular-nums"] }}>{props.index + 1}</Text>}>
              <Pulse />
            </If>
          </View>
          <View class="absolute scale-60 opacity-0 group-hover:scale-100 group-hover:opacity-100" style={quick}>
            <Icon name={active() && app.playing() ? "pause" : "play"} size={18} color={c.brass()} />
          </View>
        </View>
        <If when={props.art}><Cover name={t().album} hue={t().hue} size={34} /></If>
        <View class="gap-px" style={{ flex: 1.25 }}>
          <Text style={{ fontFamily: SANS, fontSize: 14.5, color: c.ink(), numberOfLines: 1 }}>{t().title}</Text>
          <Text style={{ fontFamily: SANS, fontSize: 12, color: c.dim(), numberOfLines: 1 }}>{t().artist}</Text>
        </View>
        <If when={props.wide}>
          <View class="flex-1 flex-row">
            <Button class="rounded" onPress={() => go({ kind: "album", name: t().album })} accessibilityLabel={`Open the album ${t().album}`}>
              <Text class="hover:underline" style={{ fontFamily: SANS, fontSize: 13, color: c.dim(), numberOfLines: 1 }}>{t().album}</Text>
            </Button>
          </View>
        </If>
        <View class="flex-row items-center">
          <View class="opacity-0 group-hover:opacity-100" style={{ ...quick, ...(added() === props.id ? { opacity: 1 } : {}) }}>
            <IconButton testID={`enqueue-${props.id}`} icon={added() === props.id ? "check" : "plus"} label={added() === props.id ? "Added" : "Add to the queue"} size={30} iconSize={16} color={added() === props.id ? c.brass() : c.ink()} onPress={() => enqueue(props.id)} />
          </View>
          <View class={t().liked ? "" : "opacity-0 group-hover:opacity-100"} style={quick}>
            <Heart testID={`like-${props.id}`} id={props.id} liked={t().liked} title={t().title} size={30} />
          </View>
        </View>
        <Text style={{ width: 38, textAlign: "right", fontFamily: SANS, fontSize: 13, color: c.dim(), fontVariant: ["tabular-nums"] }}>{clock(t().durationSec)}</Text>
      </View>
    </View>
  );
}

function Tracks(props: { place: Place; width: number }) {
  const where = props.place; // this sheet is made anew for each place
  const all = computed(() => placeTracks(where));
  const ids = computed(() => { const q = filter().trim().toLowerCase(); return all().filter((t) => matches(t, q)).map((t) => t.id); });
  const list = () => (where.kind === "playlist" ? app.playlists().find((p) => p.id === where.id) : undefined);
  const album = () => (where.kind === "album" ? albums().find((a) => a.name === where.name) : undefined);
  const title = () => list()?.name ?? album()?.name ?? (where.kind === "liked" ? "Liked" : "All tracks");
  const extent = () => (filter().trim() ? `${ids().length} of ${all().length} tracks` : `${all().length} tracks, ${span(all().reduce((n, t) => n + t.durationSec, 0))}`);
  const detail = () => (list() ? list()!.description : album() ? `${album()!.artist}, ${album()!.year}. ${extent()}` : extent());
  const narrow = () => props.width < 500; // the smallest window with the queue open
  return (
    <View class="flex-1">
      <Header
        title={title()}
        detail={detail()}
        extent={list() && props.width > 695 ? extent() : undefined}
        lead={where.kind === "album" ? <View style={{ marginLeft: -8, marginRight: -6, marginBottom: 8 }}><IconButton testID="back" icon="back" label="All albums" color={c.ink()} onPress={() => go({ kind: "albums" })} /></View> : undefined}
        art={list() ? <Cover name={list()!.name} hue={list()!.hue} size={52} radius={4} /> : album() ? <View sharedElement={`album-${album()!.name}`} sharedTransition={{ type: "spring", stiffness: 380, damping: 34 }}><Cover name={album()!.name} hue={album()!.hue} size={52} radius={4} /></View> : undefined}
      >
        <View class="flex-row items-center gap-3" style={{ paddingBottom: 2 }}>
          <Filter narrow={narrow()} />
          <Button
            testID="play-all"
            accessibilityLabel="Play all"
            disabled={ids().length === 0}
            onPress={() => playAll(ids())}
            class="flex-row items-center justify-center rounded-full active:scale-95 disabled:opacity-40"
            style={{ height: 34, paddingLeft: narrow() ? 9 : 11, paddingRight: narrow() ? 9 : 15, gap: 6, borderWidth: 1, borderColor: c.brass(), ...quick }}
            hoverStyle={{ backgroundColor: c.brass() + "24" }}
            tooltip={<Tip label="Plays these and replaces the queue" placement="bottom" />}
          >
            <Icon name="play" size={15} color={c.brass()} />
            <If when={!narrow()}><Text style={{ fontFamily: SANS, fontSize: 13, color: c.brass() }}>Play all</Text></If>
          </Button>
        </View>
      </Header>
      <If
        when={ids().length > 0}
        else={
          <View class="flex-1 items-center justify-center gap-2" style={{ paddingBottom: 40 }}>
            <Text style={{ fontFamily: SERIF, fontStyle: "italic", fontSize: 20, color: c.ink() }}>{filter() ? "Nothing at this depth" : "Nothing liked yet"}</Text>
            <Text style={{ fontFamily: SANS, fontSize: 13, color: c.dim() }}>{filter() ? `No title, artist, album or genre matches “${filter()}”.` : "Press the heart on a track to keep it here."}</Text>
          </View>
        }
      >
        <Scroll testID="tracks" class="flex-1" smoothWheel fadingEdgeLength={22} contentStyle={{ paddingBottom: 18 }}>
          <Each of={ids()}>{(id, i) => <TrackRow id={id()} index={i()} wide={props.width > 560 && where.kind !== "album"} art={where.kind !== "album"} />}</Each>
        </Scroll>
      </If>
    </View>
  );
}

function AlbumCard(props: { album: Album; index: number; size: number }) {
  const enter = createMotion({ enter: "fadeInUp", delay: Math.min(props.index, 12) * 30, duration: 420, easing: motion.out });
  const here = () => app.playing() && props.album.ids.includes(app.currentId() ?? "");
  return (
    <View class="group" style={{ width: props.size, gap: 8, ...enter.style }} testID={`album-${props.index}`} role="button" accessibilityLabel={`Open ${props.album.name} by ${props.album.artist}`} onPress={() => go({ kind: "album", name: props.album.name })}>
      <View class="group-hover:-translate-y-1" style={{ borderRadius: 4, transitionProperty: "transform, box-shadow", transitionDuration: motion.base, transitionTimingFunction: "ease-out", boxShadow: "0 5px 14px rgba(0,0,0,0.28)" }}>
        <View sharedElement={`album-${props.album.name}`} sharedTransition={{ type: "spring", stiffness: 380, damping: 34 }}>
          <Cover name={props.album.name} hue={props.album.hue} size={props.size} radius={4} />
        </View>
        <View class={here() ? "absolute" : "absolute translate-y-1.5 opacity-0 group-hover:translate-y-0 group-hover:opacity-100"} style={{ right: 9, bottom: 9, ...quick }}>
          <PlayButton size={38} playing={here()} label={here() ? "Pause" : `Play ${props.album.name}`} onPress={() => (here() ? app.pause() : playAll(props.album.ids))} />
        </View>
      </View>
      <View class="gap-px">
        <Text style={{ fontFamily: SANS, fontSize: 14, color: here() ? c.brass() : c.ink(), numberOfLines: 1 }}>{props.album.name}</Text>
        <Text style={{ fontFamily: SANS, fontSize: 12, color: c.dim(), numberOfLines: 1 }}>{props.album.artist}</Text>
      </View>
    </View>
  );
}

function Albums(props: { width: number }) {
  const GAP = 20;
  const inner = () => Math.max(200, props.width - PAD * 2);
  const columns = () => Math.max(2, Math.floor((inner() + GAP) / (138 + GAP)));
  const size = () => Math.floor((inner() - GAP * (columns() - 1)) / columns());
  const shown = computed(() => { const q = filter().trim().toLowerCase(); return albums().filter((a) => a.ids.some((id) => matches(track(id)!, q))); });
  return (
    <View class="flex-1">
      <Header title="Albums" detail={`${albums().length} albums by ${new Set(albums().map((a) => a.artist)).size} artists`}><Filter /></Header>
      <Scroll testID="albums" class="flex-1" smoothWheel fadingEdgeLength={22} contentStyle={{ flexDirection: "row", flexWrap: "wrap", gap: GAP, paddingHorizontal: PAD, paddingTop: 6, paddingBottom: 24 }}>
        <Each of={shown()} key={(a) => a.name}>{(a, i) => <AlbumCard album={a()} index={i()} size={size()} />}</Each>
      </Scroll>
    </View>
  );
}

export function Library() {
  const width = signal(712);
  return (
    <View testID="library" class="flex-1" onLayout={({ bounds }) => width.set(bounds.size.width)}>
      {place().kind === "albums" ? <Albums width={width()} /> : <Tracks place={place()} width={width()} />}
    </View>
  );
}
