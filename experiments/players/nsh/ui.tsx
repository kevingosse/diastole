// The app's styled controls: icons, buttons, sliders and small type. Screens compose these.
import { Canvas, createMotion, Path2D, Text, View, type JSX } from "nsh";
import { Button, Slider, Tooltip } from "nsh/base";
import { app } from "./host";
import { c, motion, quick, SANS } from "./theme";

const ICONS = {
  play: { d: "M8 5.2v13.6a.6.6 0 0 0 .92.5l10.4-6.8a.6.6 0 0 0 0-1L8.92 4.7A.6.6 0 0 0 8 5.2z", fill: true },
  pause: { d: "M7 5h3.4v14H7zM13.6 5H17v14h-3.4z", fill: true },
  next: { d: "M5.5 6.1v11.8a.6.6 0 0 0 .94.5l8.4-5.9a.6.6 0 0 0 0-1l-8.4-5.9a.6.6 0 0 0-.94.5zM16.6 5.5h2.2v13h-2.2z", fill: true },
  prev: { d: "M18.5 6.1v11.8a.6.6 0 0 1-.94.5l-8.4-5.9a.6.6 0 0 1 0-1l8.4-5.9a.6.6 0 0 1 .94.5zM5.2 5.5h2.2v13H5.2z", fill: true },
  shuffle: { d: "M16 3h5v5M4 20L21 3M21 16v5h-5M15 15l6 6M4 4l5 5" },
  repeat: { d: "M17 1l4 4-4 4M3 11V9a4 4 0 0 1 4-4h14M7 23l-4-4 4-4M21 13v2a4 4 0 0 1-4 4H3" },
  repeatOne: { d: "M17 1l4 4-4 4M3 11V9a4 4 0 0 1 4-4h14M7 23l-4-4 4-4M21 13v2a4 4 0 0 1-4 4H3M10.8 10.4l1.6-1v5.2" },
  heart: { d: "M20.84 4.61a5.5 5.5 0 0 0-7.78 0L12 5.67l-1.06-1.06a5.5 5.5 0 0 0-7.78 7.78l1.06 1.06L12 21.23l7.78-7.78 1.06-1.06a5.5 5.5 0 0 0 0-7.78z" },
  volume: { d: "M11 5L6 9H2.5v6H6l5 4zM15.5 8.5a5 5 0 0 1 0 7M18.6 5.4a9.4 9.4 0 0 1 0 13.2" },
  volumeLow: { d: "M11 5L6 9H2.5v6H6l5 4zM15.5 8.5a5 5 0 0 1 0 7" },
  mute: { d: "M11 5L6 9H2.5v6H6l5 4zM16 9.5l5 5M21 9.5l-5 5" },
  close: { d: "M6 6l12 12M18 6L6 18" },
  plus: { d: "M12 5v14M5 12h14" },
  check: { d: "M4.5 12.5l5 5L19.5 7" },
  search: { d: "M11 18.5a7.5 7.5 0 1 0 0-15 7.5 7.5 0 0 0 0 15zM21 21l-4.6-4.6" },
  expand: { d: "M15 3h6v6M9 21H3v-6M21 3l-7 7M3 21l7-7" },
  collapse: { d: "M4 14h6v6M20 10h-6V4M14 10l7-7M3 21l7-7" },
  course: { d: "M6 21a2.5 2.5 0 1 0 0-5 2.5 2.5 0 0 0 0 5zM18 8a2.5 2.5 0 1 0 0-5 2.5 2.5 0 0 0 0 5zM8.5 18.5H15a3.2 3.2 0 0 0 0-6.5H9a3.2 3.2 0 0 1 0-6.5h6.5" },
  waves: { d: "M2 6.5c.6.5 1.2 1 2.5 1 2.5 0 2.5-2 5-2 2.6 0 2.4 2 5 2 2.5 0 2.5-2 5-2 1.3 0 1.9.5 2.5 1M2 12.5c.6.5 1.2 1 2.5 1 2.5 0 2.5-2 5-2 2.6 0 2.4 2 5 2 2.5 0 2.5-2 5-2 1.3 0 1.9.5 2.5 1M2 18.5c.6.5 1.2 1 2.5 1 2.5 0 2.5-2 5-2 2.6 0 2.4 2 5 2 2.5 0 2.5-2 5-2 1.3 0 1.9.5 2.5 1" },
  sheets: { d: "M12 3L2.5 8 12 13l9.5-5zM2.5 12.5L12 17.5l9.5-5M2.5 16.8l9.5 5 9.5-5" },
  up: { d: "M5 4h14M12 20V9M6.5 14L12 8.5l5.5 5.5" },
  back: { d: "M19 12H5M11.5 18.5L5 12l6.5-6.5" },
  sun: { d: "M12 16.5a4.5 4.5 0 1 0 0-9 4.5 4.5 0 0 0 0 9zM12 1.8v2.4M12 19.8v2.4M4.8 4.8l1.7 1.7M17.5 17.5l1.7 1.7M1.8 12h2.4M19.8 12h2.4M4.8 19.2l1.7-1.7M17.5 6.5l1.7-1.7" },
  moon: { d: "M20.5 13.2A8.6 8.6 0 1 1 10.8 3.5a6.8 6.8 0 0 0 9.7 9.7z" },
} as const satisfies Record<string, { d: string; fill?: boolean }>;
export type IconName = keyof typeof ICONS;
const paths = new Map<IconName, Path2D>();
const pathOf = (name: IconName) => { let p = paths.get(name); if (!p) paths.set(name, (p = new Path2D(ICONS[name].d))); return p; };

export function Icon(props: { name: IconName; size?: number; color: string; fill?: string }) {
  return (
    <Canvas
      style={{ width: props.size ?? 18, height: props.size ?? 18 }}
      draw={(cx, { width }) => {
        const p = pathOf(props.name), solid = (ICONS[props.name] as { fill?: boolean }).fill;
        cx.scale(width / 24, width / 24);
        if (solid || props.fill) { cx.fillStyle = props.fill ?? props.color; cx.fill(p); }
        if (!solid) { cx.strokeStyle = props.color; cx.lineWidth = 1.8; cx.lineCap = "round"; cx.lineJoin = "round"; cx.stroke(p); }
      }}
    />
  );
}

export function Tip(props: { label: string; keys?: string; placement?: "top" | "bottom" | "left" | "right" }) {
  return (
    <Tooltip
      placement={props.placement ?? "top"}
      offset={8}
      delay={420}
      class="flex-row items-center gap-2 transition duration-150"
      startingStyle={{ opacity: 0, translate: [0, props.placement === "bottom" ? -4 : 4] }}
      endingStyle={{ opacity: 0 }}
      style={{ backgroundColor: c.land(), borderRadius: 4, paddingHorizontal: 9, paddingVertical: 5, boxShadow: "0 6px 18px rgba(0,0,0,0.28)" }}
    >
      <Text style={{ color: c.landInk(), fontFamily: SANS, fontSize: 12 }}>{props.label}</Text>
      <If when={props.keys}><Text style={{ color: c.landInk(), opacity: 0.62, fontFamily: SANS, fontSize: 12 }}>{props.keys}</Text></If>
    </Tooltip>
  );
}

/** A round button around one icon. `on` marks a toggle that is active. */
export function IconButton(props: {
  icon: IconName; label: string; keys?: string; onPress: () => void; on?: boolean; size?: number; iconSize?: number;
  color?: string; fill?: string; testID?: string; tip?: "top" | "bottom" | "left"; toggle?: boolean;
}) {
  return (
    <Button
      testID={props.testID}
      accessibilityLabel={props.label}
      accessibilityState={props.toggle ? { pressed: !!props.on } : undefined}
      onPress={props.onPress}
      class="items-center justify-center rounded-full active:scale-88"
      style={{ width: props.size ?? 34, height: props.size ?? 34, ...quick }}
      hoverStyle={{ backgroundColor: c.ink() + "1c" }}
      focusVisibleStyle={{ outlineWidth: 2, outlineColor: c.land(), outlineOffset: 1 }}
      tooltip={<Tip label={props.label} keys={props.keys} placement={props.tip} />}
    >
      <Icon name={props.icon} size={props.iconSize ?? 18} color={props.on ? c.mark() : props.color ?? c.dim()} fill={props.fill} />
      <View
        class="absolute rounded-full"
        style={{ bottom: 2, width: 4, height: 4, backgroundColor: c.mark(), opacity: props.toggle && props.on ? 1 : 0, scale: props.toggle && props.on ? 1 : 0.2, ...quick }}
      />
    </Button>
  );
}

/** The like toggle: beats once when it turns on. */
export function Heart(props: { id: string; liked: boolean; title: string; size?: number; testID?: string }) {
  const beat = createMotion();
  return (
    <View style={beat.style}>
      <IconButton
        testID={props.testID}
        icon="heart"
        label={props.liked ? "Unlike" : "Like"}
        size={props.size ?? 34}
        iconSize={Math.round((props.size ?? 34) * 0.5)}
        color={props.liked ? c.mark() : c.dim()}
        fill={props.liked ? c.mark() : undefined}
        onPress={() => { if (!props.liked) beat.play("heartbeat", { duration: 620 }); app.toggleLike(props.id); }}
      />
    </View>
  );
}

/** Play or pause: chart buff, the one filled control. The glyphs turn into each other. */
export function PlayButton(props: { size: number; playing: boolean; label: string; onPress: () => void; testID?: string; keys?: string }) {
  const glyph = (name: "play" | "pause", shown: () => boolean): JSX.Element => (
    <View class="absolute inset-0 items-center justify-center" style={{ opacity: shown() ? 1 : 0, scale: shown() ? 1 : 0.5, rotate: shown() ? "0deg" : name === "play" ? "-60deg" : "60deg", transitionProperty: "opacity, transform", transitionDuration: motion.base, transitionTimingFunction: "ease-out" }}>
      <Icon name={name} size={Math.round(props.size * 0.46)} color={c.landInk()} />
    </View>
  );
  return (
    <Button
      testID={props.testID}
      accessibilityLabel={props.label}
      onPress={props.onPress}
      class="rounded-full active:scale-92 hover:scale-105"
      style={{ width: props.size, height: props.size, backgroundColor: c.land(), boxShadow: "0 1px 0 rgba(255,255,255,0.35) inset, 0 6px 14px rgba(0,0,0,0.34)", ...quick }}
      hoverStyle={{ backgroundColor: c.landHi() }}
      focusVisibleStyle={{ outlineWidth: 2, outlineColor: c.ink(), outlineOffset: 2 }}
      tooltip={<Tip label={props.label} keys={props.keys} />}
    >
      {glyph("play", () => !props.playing)}
      {glyph("pause", () => props.playing)}
    </Button>
  );
}

/** Three bars that follow the real spectrum: the row that is playing. */
export function Pulse(props: { size?: number }) {
  return (
    <Canvas
      accessibilityLabel="Playing"
      style={{ width: props.size ?? 16, height: props.size ?? 16 }}
      draw={(cx, { width, height }) => {
        const s = app.spectrum();
        cx.fillStyle = c.mark();
        [3, 11, 19, 27].forEach((band, i) => {
          const v = 0.16 + Math.min(1, (s[band] ?? 0) * 1.35) * 0.84, w = 2.4, gap = (width - w * 4) / 3;
          cx.beginPath();
          cx.roundRect(i * (w + gap), height - v * height, w, v * height, 1);
          cx.fill();
        });
      }}
    />
  );
}

export function VolumeSlider(props: { width: number }) {
  return (
    <Slider
      testID="volume"
      value={app.volume() * 100}
      step={1}
      onChange={({ value }) => app.setVolume((value as number) / 100)}
      accessibilityLabel="Volume"
      style={{ width: props.width }}
      trackStyle={{ height: 28, justifyContent: "center" }}
      indicatorStyle={{ height: 4, borderRadius: 2, backgroundColor: c.ink() + "33" }}
      rangeStyle={{ borderRadius: 2, backgroundColor: c.ink() }}
      thumbClass="transition duration-150 scale-60 group-hover:scale-100 data-dragging:scale-115"
      thumbStyle={{ width: 13, height: 13, borderRadius: 7, backgroundColor: c.ink(), boxShadow: "0 1px 4px rgba(0,0,0,0.4)" }}
      renderThumb={() => (
        <View class="absolute left-1/2 -translate-x-1/2 opacity-0 transition-opacity group-data-dragging:opacity-100" style={{ bottom: 20, borderRadius: 4, paddingHorizontal: 6, paddingVertical: 2, backgroundColor: c.land() }}>
          <Text class="whitespace-nowrap" style={{ color: c.landInk(), fontFamily: SANS, fontSize: 11, fontVariant: ["tabular-nums"] }}>{Math.round(app.volume() * 100)}</Text>
        </View>
      )}
    />
  );
}
