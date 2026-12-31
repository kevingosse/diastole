// The queue as a plotted course: each track is a waypoint on the magenta line, with the time until it is reached.
import { Canvas, computed, createMotion, LayoutAnimation, Scroll, signal, Text, View, windowSize } from "nsh";
import { app } from "./host";
import { clock, current, immersive, span, toggleImmersive, track } from "./store";
import { Cover } from "./Relief";
import { c, quick, SANS, SERIF, tide } from "./theme";
import { IconButton } from "./ui";

export const COURSE_WIDTH = 272;
const ROW = 54;
const wanted = signal<boolean | null>(null); // null: as the window's width allows
export const courseShown = () => wanted() ?? windowSize().width >= 1060;

const glide = () => LayoutAnimation.configureNext({
  duration: 300,
  create: { type: "easeOut", property: "opacity", duration: 220 },
  update: { type: "bezier", bezier: [0.22, 1, 0.36, 1] },
  delete: { type: "easeIn", property: "opacity", duration: 120 },
});

export function toggleCourse() {
  const show = immersive() ? true : !courseShown();
  if (immersive()) toggleImmersive(); else glide();
  wanted.set(show);
}

interface Stop { key: string; id: string; index: number; away: number }
const left = computed(() => Math.max(0, Math.ceil((current()?.durationSec ?? 0) - app.positionSec())));
const stops = computed<Stop[]>(() => {
  const seen = new Map<string, number>();
  let away = 0;
  return app.queue().map((id, index) => {
    const n = seen.get(id) ?? 0;
    seen.set(id, n + 1);
    const stop = { key: `${id}#${n}`, id, index, away };
    away += track(id)?.durationSec ?? 0;
    return stop;
  });
});
const total = computed(() => app.queue().reduce((sum, id) => sum + (track(id)?.durationSec ?? 0), 0));

function Waypoint(props: { stop: Stop; order: number }) {
  const t = () => track(props.stop.id);
  const enter = createMotion({ enter: "fadeInRight", delay: 120 + Math.min(props.order, 9) * 34, duration: 380 });
  const line = signal<"before" | "after" | null>(null);
  const drop = (from: number, after: boolean) => {
    let to = props.stop.index + (after ? 1 : 0);
    if (from < to) to -= 1;
    if (to !== from) { glide(); app.moveInQueue(from, to); }
  };
  return (
    <View
      testID={`queue-${props.stop.index}`}
      class="group flex-row items-center data-dragging:opacity-30"
      dragValue={props.stop.index}
      dragPreview={
        <View class="flex-row items-center gap-2" style={{ backgroundColor: c.land(), borderRadius: 4, paddingLeft: 6, paddingRight: 12, paddingVertical: 6, boxShadow: "0 10px 24px rgba(0,0,0,0.4)" }}>
          <Cover name={t()?.album ?? ""} hue={t()?.hue ?? 0} size={26} />
          <Text style={{ fontFamily: SANS, fontSize: 13, color: c.landInk() }}>{t()?.title}</Text>
        </View>
      }
      canDrop={(from) => from !== props.stop.index}
      onDragOver={({ y, height }) => line.set(y > height / 2 ? "after" : "before")}
      onDragLeave={() => line.set(null)}
      onDrop={({ value, y, height }) => { line.set(null); drop(value as number, y > height / 2); }}
      onPress={() => { const id = props.stop.id; glide(); app.removeFromQueue(props.stop.index); app.play(id); }}
      accessibilityLabel={`Play ${t()?.title} now`}
      role="button"
      style={{ height: ROW, paddingLeft: 20, paddingRight: 10, gap: 10, ...enter.style }}
      hoverStyle={{ backgroundColor: c.bank() }}
    >
      {/* The course line, and this waypoint on it. */}
      <Canvas
        style={{ width: 13, height: ROW }}
        draw={(cx, { width, height }) => {
          const x = width / 2, mid = height / 2, mark = c.mark(), first = props.stop.index === 0, last = props.stop.index === stops().length - 1;
          cx.strokeStyle = mark;
          cx.lineWidth = 1.5;
          cx.setLineDash([5, 4]);
          cx.beginPath();
          cx.moveTo(x, 0);
          cx.lineTo(x, mid - 7);
          if (!last) { cx.moveTo(x, mid + 7); cx.lineTo(x, height); }
          cx.stroke();
          cx.setLineDash([]);
          cx.beginPath();
          cx.arc(x, mid, first ? 5 : 4, 0, Math.PI * 2);
          if (first) { cx.fillStyle = mark; cx.fill(); } else cx.stroke();
        }}
      />
      <Cover name={t()?.album ?? ""} hue={t()?.hue ?? 0} size={36} />
      <View class="flex-1 gap-0.5">
        <Text style={{ fontFamily: SANS, fontSize: 14, color: c.ink(), numberOfLines: 1 }}>{t()?.title}</Text>
        <Text style={{ fontFamily: SANS, fontSize: 12, color: c.dim(), numberOfLines: 1 }}>{t()?.artist}</Text>
      </View>
      <Text class="group-hover:opacity-0" style={{ fontFamily: SANS, fontSize: 12, color: c.dim(), fontVariant: ["tabular-nums"], paddingRight: 8, ...quick }}>{`in ${clock(left() + props.stop.away)}`}</Text>
      <View class="absolute flex-row opacity-0 group-hover:opacity-100" style={{ right: 8, ...quick }}>
        <If when={props.stop.index > 0}>
          <IconButton icon="up" label="Play next" size={28} iconSize={15} color={c.ink()} onPress={() => { glide(); app.moveInQueue(props.stop.index, 0); }} />
        </If>
        <IconButton testID={`unqueue-${props.stop.index}`} icon="close" label="Remove" size={28} iconSize={15} color={c.ink()} onPress={() => { glide(); app.removeFromQueue(props.stop.index); }} />
      </View>
      <View class="absolute left-0 right-0" style={{ pointerEvents: "none", height: 2, backgroundColor: c.land(), opacity: line() ? 1 : 0, ...(line() === "after" ? { bottom: -1 } : { top: -1 }) }} />
    </View>
  );
}

export function Course() {
  return (
    <View testID="queue" style={{ width: COURSE_WIDTH, backgroundColor: c.shelf(), ...tide }}>
      <View class="justify-end gap-0.5" style={{ height: 84, paddingHorizontal: 20, paddingBottom: 12 }}>
        <Text role="header" style={{ fontFamily: SERIF, fontStyle: "italic", fontSize: 24, lineHeight: 34, letterSpacing: -0.2, color: c.ink() }}>Up next</Text>
        <Text testID="queue-count" style={{ fontFamily: SANS, fontSize: 13, color: c.dim() }}>{stops().length ? `${stops().length} tracks, ${span(total())}` : "Nothing queued"}</Text>
      </View>
      <If
        when={stops().length > 0}
        else={
          <View class="flex-1 items-center justify-center gap-2" style={{ paddingHorizontal: 32, paddingBottom: 40 }}>
            <Text style={{ fontFamily: SERIF, fontStyle: "italic", fontSize: 18, color: c.ink(), textAlign: "center" }}>No course set</Text>
            <Text style={{ fontFamily: SANS, fontSize: 13, lineHeight: 19, color: c.dim(), textAlign: "center" }}>Add tracks with the plus on any row. Until then, the library plays in order.</Text>
          </View>
        }
      >
        <Scroll class="flex-1" smoothWheel fadingEdgeLength={20} contentStyle={{ paddingBottom: 16 }}>
          <Each of={stops()} key={(s) => s.key}>{(s, i) => <Waypoint stop={s()} order={i()} />}</Each>
        </Scroll>
      </If>
    </View>
  );
}
