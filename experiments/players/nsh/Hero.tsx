// Now playing: the live relief with the track's name on it, the transport, and the chart's graduated border as the
// timeline.
import { Canvas, createMotion, effect, signal, Text, View, windowSize } from "nsh";
import { Button, Slider, TitleBar } from "nsh/base";
import { titleBar } from "nsh/desktop";
import { app } from "./host";
import { clock, current, go, immersive, toggleImmersive, togglePlay, track } from "./store";
import { placeIsland, Relief } from "./Relief";
import { c, motion, SANS, SERIF, tide } from "./theme";
import { Heart, IconButton, PlayButton, VolumeSlider } from "./ui";
import { courseShown, toggleCourse } from "./Course";

export const heroHeight = () => Math.max(248, Math.min(400, Math.round(windowSize().height * 0.425)));
const PAD = 28;

/** The spectrum as lead lines dropped from the surface: 48 bands, low to high. */
function LeadLines(props: { width: number; depth: number }) {
  return (
    <Canvas
      testID="spectrum"
      accessibilityLabel="Spectrum"
      class="absolute left-0 right-0 top-0"
      style={{ height: props.depth + 8, pointerEvents: "none" }}
      draw={(cx, { width }) => {
        const s = app.spectrum(), end = width - PAD - Math.max(titleBar().right, 0) - 12, step = (end - PAD) / 47, ink = c.ink();
        for (let i = 0; i < 48; i++) {
          const v = Math.min(1, (s[i] ?? 0) * (1 + (i / 48) * 0.8)), x = PAD + i * step, y = 5 + v * (props.depth - 8);
          cx.globalAlpha = 0.16 + v * 0.5;
          cx.fillStyle = ink;
          cx.fillRect(x - 0.5, 0, 1, y);
          cx.globalAlpha = 0.45 + v * 0.55;
          cx.beginPath();
          cx.arc(x, y, 1.7 + v * 0.9, 0, Math.PI * 2);
          cx.fill();
        }
      }}
    />
  );
}

/** One track's lettering; a new one rises in as the track changes. */
function Lettering(props: { id: string; width: number }) {
  const t = () => track(props.id);
  const title = createMotion({ enter: "fadeInUp", duration: 620, easing: motion.out });
  const line = createMotion({ enter: "fadeInUp", duration: 560, delay: 90, easing: motion.out });
  const size = () => (immersive() ? Math.max(56, Math.min(96, props.width * 0.078)) : Math.max(42, Math.min(62, props.width * 0.063)));
  return (
    <View class="gap-1">
      <View style={title.style}>
        <Text testID="now-title" role="header" style={{ fontFamily: SERIF, fontStyle: "italic", fontSize: size(), lineHeight: Math.round(size() * 1.18), letterSpacing: -0.6, color: c.ink(), numberOfLines: 1 }}>{t()?.title}</Text>
      </View>
      <View class="flex-row items-center" style={line.style}>
        <Text testID="now-artist" style={{ fontFamily: SANS, fontSize: 16, color: c.ink(), numberOfLines: 1 }}>{t()?.artist}</Text>
        <Button accessibilityLabel={`Open the album ${t()?.album}`} class="group ml-1 rounded px-2 py-1" onPress={() => { const a = t()?.album; if (a) { go({ kind: "album", name: a }); if (immersive()) toggleImmersive(); } }}>
          <Text class="group-hover:underline" style={{ fontFamily: SANS, fontSize: 16, color: c.dim(), numberOfLines: 1 }}>{`${t()?.album}, ${t()?.year}`}</Text>
        </Button>
      </View>
    </View>
  );
}

function Transport(props: { width: number }) {
  const repeatLabel = () => ({ off: "Repeat is off", all: "Repeating all", one: "Repeating this track" })[app.repeat()];
  const volumeIcon = () => (app.volume() === 0 ? "mute" : app.volume() < 0.5 ? "volumeLow" : "volume");
  let before = 0.72;
  const mute = () => { if (app.volume() > 0) { before = app.volume(); app.setVolume(0); } else app.setVolume(before); };
  return (
    <View class="flex-row items-center justify-between">
      <View class="flex-row items-center gap-2" style={{ marginLeft: -11 }}>
        <IconButton testID="prev" icon="prev" label="Previous" keys="Ctrl ←" size={40} iconSize={21} color={c.ink()} onPress={app.previous} />
        <PlayButton testID="play" size={54} playing={app.playing()} label={app.playing() ? "Pause" : "Play"} keys="Space" onPress={togglePlay} />
        <IconButton testID="next" icon="next" label="Next" keys="Ctrl →" size={40} iconSize={21} color={c.ink()} onPress={app.next} />
        <View style={{ width: 6 }} />
        <IconButton testID="shuffle" toggle icon="shuffle" label={app.shuffle() ? "Shuffle is on" : "Shuffle is off"} on={app.shuffle()} onPress={() => app.setShuffle(!app.shuffle())} />
        <IconButton testID="repeat" toggle icon={app.repeat() === "one" ? "repeatOne" : "repeat"} label={repeatLabel()} on={app.repeat() !== "off"} onPress={app.cycleRepeat} />
        <If when={current()}>{(t) => <Heart testID="like" id={t().id} liked={t().liked} title={t().title} />}</If>
        <View class="flex-row items-baseline gap-1.5" style={{ marginLeft: 8 }}>
          <Text testID="elapsed" style={{ fontFamily: SANS, fontSize: 17, color: c.ink(), fontVariant: ["tabular-nums"] }}>{clock(app.positionSec())}</Text>
          <Text style={{ fontFamily: SANS, fontSize: 13, color: c.dim(), fontVariant: ["tabular-nums"] }}>{`of ${clock(current()?.durationSec ?? 0)}`}</Text>
        </View>
      </View>
      <View class="flex-row items-center rounded-full" style={{ height: 42, paddingLeft: 6, paddingRight: 6, gap: 2, backgroundColor: c.deep() + "d9", ...tide }}>
        <IconButton testID="mute" icon={volumeIcon()} label={app.volume() === 0 ? "Unmute" : "Mute"} color={c.ink()} onPress={mute} />
        <VolumeSlider width={props.width < 760 ? 72 : 104} />
        <View style={{ width: 8 }} />
        <IconButton testID="course" icon="course" label={courseShown() ? "Hide the queue" : "Show the queue"} color={courseShown() && !immersive() ? c.brass() : c.ink()} onPress={toggleCourse} />
        <IconButton testID="immerse" icon={immersive() ? "collapse" : "expand"} label={immersive() ? "Back to the library" : "Fill the window"} keys="F" color={c.ink()} onPress={toggleImmersive} />
      </View>
    </View>
  );
}

export function Hero() {
  const size = signal({ w: 984, h: 340 });
  effect(() => {
    const { w, h } = size();
    if (immersive()) placeIsland([w * 0.6, h * 0.45], Math.min(w * 0.1, h * 0.115), 0.42);
    else placeIsland([w * 0.74, h * 0.48], Math.min(w * 0.07, h * 0.142), 0.5);
  });
  return (
    <View
      testID="hero"
      onLayout={({ bounds }) => size.set({ w: bounds.size.width, h: bounds.size.height })}
      style={{ backgroundColor: c.abyss(), ...(immersive() ? { flexGrow: 1, flexBasis: 0 } : { height: heroHeight() }) }}
    >
      <Relief>
        <LeadLines width={size().w} depth={immersive() ? 150 : 56} />
        <TitleBar style={{ height: 40 }}><View /></TitleBar>
        <View class="flex-1 justify-end" style={{ paddingHorizontal: PAD, paddingBottom: 18, gap: immersive() ? 22 : 16 }}>
          <Each of={app.currentId() ? [app.currentId()!] : []}>{(id) => <Lettering id={id()} width={size().w} />}</Each>
          <Transport width={size().w} />
        </View>
      </Relief>
    </View>
  );
}

/** The timeline is the chart's graduated border: ten-second blocks, a tick and a number for each minute. */
export function Neatline() {
  const duration = () => current()?.durationSec ?? 1;
  const width = signal(984);
  const peek = signal<{ x: number; on: boolean }>({ x: 0, on: false }); // the pointer on the scale: the time there
  return (
    <View
      testID="neatline"
      onLayout={({ bounds }) => width.set(bounds.size.width)}
      onMouseMove={(e) => peek.set({ x: Math.max(0, Math.min(width(), e.position.x)), on: e.pressedButton === null })}
      onMouseLeave={() => peek.set({ ...peek(), on: false })}
      style={{ height: 38, backgroundColor: c.abyss(), ...tide }}
    >
      <Canvas
        class="absolute inset-0"
        draw={(cx, { width: w }) => {
          const total = duration(), at = Math.min(1, app.positionSec() / total) * w, x = (s: number) => (s / total) * w;
          const land = c.land(), shoal = c.shoal(), ink = c.ink(), faint = c.faint();
          for (let i = 0, s = 0; s < total; i++, s += 10) {
            const a = x(s), b = Math.min(w, x(s + 10));
            const cut = Math.max(a, Math.min(b, at));
            if (cut > a) { cx.globalAlpha = i % 2 ? 0.42 : 1; cx.fillStyle = land; cx.fillRect(a, 0, cut - a, 8); }
            if (b > cut) { cx.globalAlpha = i % 2 ? 0.38 : 1; cx.fillStyle = shoal; cx.fillRect(cut, 0, b - cut, 8); }
          }
          cx.font = "11px Bahnschrift";
          cx.textAlign = "center";
          for (let s = 10; s < total; s += 10) {
            const minute = s % 60 === 0, px = Math.round(x(s)) + 0.5;
            cx.globalAlpha = s <= app.positionSec() ? 0.95 : 0.5;
            cx.fillStyle = ink;
            cx.fillRect(px - 0.5, 8, 1, minute ? 9 : s % 30 === 0 ? 6 : 3);
            if (minute && w - px > 22) { cx.globalAlpha = 1; cx.fillStyle = s <= app.positionSec() ? ink : faint; cx.fillText(`${s / 60} min`, px, 30); }
          }
          cx.globalAlpha = 1;
        }}
      />
      <Slider
        testID="seek"
        class="absolute inset-0"
        value={Math.min(app.positionSec(), duration())}
        min={0}
        max={duration()}
        step={0}
        onChange={({ value }) => app.seek(value as number)}
        accessibilityLabel="Position"
        trackStyle={{ height: 38, cursor: "pointer" }}
        indicatorStyle={{ height: 38 }}
        thumbStyle={{ width: 15, height: 38, alignItems: "center" }}
        renderThumb={() => (
          <View class="flex-1 items-center">
            <View style={{ width: 2, height: 21, backgroundColor: c.mark() }} />
            <View class="absolute transition duration-150 group-hover:scale-130 group-data-dragging:scale-150" style={{ top: -5, width: 11, height: 11, rotate: "45deg", borderRadius: 2, backgroundColor: c.mark(), boxShadow: "0 1px 5px rgba(0,0,0,0.45)" }} />
            <View class="absolute opacity-0 transition-opacity duration-150 group-data-dragging:opacity-100" style={{ bottom: 47, borderRadius: 4, paddingHorizontal: 8, paddingVertical: 3, backgroundColor: c.land(), boxShadow: "0 4px 12px rgba(0,0,0,0.3)" }}>
              <Text class="whitespace-nowrap" style={{ color: c.landInk(), fontFamily: SANS, fontSize: 13, fontVariant: ["tabular-nums"] }}>{clock(app.positionSec())}</Text>
            </View>
          </View>
        )}
      />
      <View class="absolute items-center" style={{ pointerEvents: "none", top: -25, left: -30, width: 60, translate: [peek().x, 0], opacity: peek().on ? 1 : 0, transitionProperty: "opacity", transitionDuration: motion.quick }}>
        <View style={{ borderRadius: 4, paddingHorizontal: 7, paddingVertical: 2, backgroundColor: c.land() }}>
          <Text class="whitespace-nowrap" style={{ color: c.landInk(), fontFamily: SANS, fontSize: 12, fontVariant: ["tabular-nums"] }}>{clock((peek().x / width()) * duration())}</Text>
        </View>
        <View style={{ width: 1, height: 17, backgroundColor: c.land() }} />
      </View>
    </View>
  );
}
