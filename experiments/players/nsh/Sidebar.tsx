// The legend: where to go in the library, and the chart's day or dusk palette.
import { signal, Text, View, type JSX } from "nsh";
import { Button, TitleBar } from "nsh/base";
import { app } from "./host";
import { albums, current, filter, go, navKey, place, placeKey, placeTracks, type Place } from "./store";
import { Cover } from "./Relief";
import { c, mode, motion, quick, SANS, SERIF, setMode, tide } from "./theme";
import { Icon, type IconName } from "./ui";

const spots = signal<Record<string, { y: number; h: number }>>({});

function Entry(props: { to: Place; label: string; count: number; icon?: IconName; art?: JSX.Element }) {
  const key = placeKey(props.to);
  const here = () => navKey(place()) === key;
  return (
    <Button
      testID={`nav-${key}`}
      selected={here()}
      onPress={() => { filter.set(""); go(props.to); }}
      onLayout={({ bounds }) => spots.update((s) => ({ ...s, [key]: { y: bounds.origin.y, h: bounds.size.height } }))}
      class="group flex-row items-center"
      style={{ height: 36, borderRadius: 5, paddingHorizontal: 10, gap: 10, ...quick }}
      hoverStyle={{ backgroundColor: here() ? undefined : c.bank() + "99" }}
    >
      <View class="items-center justify-center" style={{ width: 22, height: 22 }}>
        {props.art}
        <If when={props.icon}>{(name) => <Icon name={name()} size={18} color={here() ? c.landInk() : c.dim()} />}</If>
      </View>
      <Text class="flex-1" style={{ fontFamily: SANS, fontSize: 14, color: here() ? c.landInk() : c.ink(), numberOfLines: 1, ...quick }}>{props.label}</Text>
      <Text style={{ fontFamily: SANS, fontSize: 12, color: here() ? c.landInk() : c.faint(), fontVariant: ["tabular-nums"], ...quick }}>{props.count}</Text>
    </Button>
  );
}

function PaletteSwitch() {
  const half = (value: "day" | "dusk", icon: IconName, label: string) => (
    <Button testID={`mode-${value}`} role="radio" accessibilityState={{ checked: mode() === value }} accessibilityLabel={`${label} palette`} onPress={() => setMode(value)} class="flex-1 flex-row items-center justify-center gap-1.5">
      <Icon name={icon} size={14} color={mode() === value ? c.ink() : c.faint()} />
      <Text style={{ fontFamily: SANS, fontSize: 12.5, color: mode() === value ? c.ink() : c.faint(), ...quick }}>{label}</Text>
    </Button>
  );
  const width = signal(180);
  return (
    <View role="radiogroup" accessibilityLabel="Palette" class="flex-row" onLayout={({ bounds }) => width.set(bounds.size.width)} style={{ height: 32, borderRadius: 16, backgroundColor: c.abyss(), ...tide }}>
      <View class="absolute" style={{ top: 3, bottom: 3, left: 3, width: width() / 2 - 3, borderRadius: 13, backgroundColor: c.bank(), translate: [mode() === "day" ? 0 : width() / 2 - 3, 0], transitionProperty: "transform, colors", transitionDuration: motion.base, transitionTimingFunction: "cubic-bezier(0.16, 1, 0.3, 1)" }} />
      {half("day", "sun", "Day")}
      {half("dusk", "moon", "Dusk")}
    </View>
  );
}

export function Sidebar(props: { width: number }) {
  const spot = () => spots()[navKey(place())];
  return (
    <View testID="sidebar" style={{ width: props.width, backgroundColor: c.shelf(), ...tide }}>
      <TitleBar style={{ height: 64 }}>
        <View class="flex-row items-center" style={{ paddingLeft: 20, gap: 10, paddingTop: 6 }}>
          <Cover name="Soundings" hue={current()?.hue ?? 205} size={24} radius={12} />
          <Text style={{ fontFamily: SERIF, fontStyle: "italic", fontSize: 22, letterSpacing: -0.2, color: c.ink() }}>Soundings</Text>
        </View>
      </TitleBar>
      <View style={{ marginHorizontal: 10, paddingTop: 6, gap: 2 }}>
        {/* The selection is one piece of land that slides between entries. */}
        <View
          class="absolute left-0 right-0"
          style={{ pointerEvents: "none", top: 0, height: spot()?.h ?? 36, borderRadius: 5, backgroundColor: c.land(), opacity: spot() ? 1 : 0, translate: [0, spot()?.y ?? 0], transitionProperty: "transform", transitionDuration: 320, transitionTimingFunction: "cubic-bezier(0.16, 1, 0.3, 1)" }}
        />
        <Entry to={{ kind: "all" }} label="All tracks" icon="waves" count={app.tracks().length} />
        <Entry to={{ kind: "albums" }} label="Albums" icon="sheets" count={albums().length} />
        <Entry to={{ kind: "liked" }} label="Liked" icon="heart" count={placeTracks({ kind: "liked" }).length} />
        <Text role="header" style={{ fontFamily: SERIF, fontStyle: "italic", fontSize: 15, color: c.dim(), paddingLeft: 10, paddingTop: 20, paddingBottom: 6 }}>Playlists</Text>
        <Each of={app.playlists()} key={(p) => p.id}>
          {(p) => <Entry to={{ kind: "playlist", id: p().id }} label={p().name} count={p().trackIds.length} art={<Cover name={p().name} hue={p().hue} size={22} />} />}
        </Each>
      </View>
      <View class="flex-1" />
      <View style={{ padding: 14 }}><PaletteSwitch /></View>
    </View>
  );
}
