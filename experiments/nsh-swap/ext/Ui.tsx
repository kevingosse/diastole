import { createMotion, signal, Text, View } from "nsh";
const V = 1;
const items = Array.from({ length: 40 }, (_, i) => ({ id: i, title: `Card ${i} of build ${V}` }));
function Card(props: { title: string; i: number }) {
  const on = signal(false);
  const m = createMotion({ enter: "fadeInUp", delay: Math.min(props.i, 10) * 10 });
  return (
    <View onPress={() => on.set(!on())} style={{ width: 180, height: 74, borderRadius: 12, padding: 12, gap: 6,
      backgroundImage: `linear-gradient(135deg, hsl(${(V * 37 + props.i * 5) % 360} 60% 38%), hsl(${(V * 37 + 60) % 360} 60% 22%))`,
      boxShadow: "0 6px 18px rgba(0,0,0,0.35)", scale: on() ? 1.05 : 1, transitionProperty: "all", transitionDuration: 200, ...m.style }}>
      <Text style={{ color: "#fff", fontWeight: "600" }}>{props.title}</Text>
      <Text style={{ color: "#ffffffaa", fontSize: 12 }}>{on() ? "on" : "off"}</Text>
    </View>
  );
}
export default function activate(api: any) {
  api.setUi(() => (
    <View style={{ flex: 1, padding: 20, gap: 14 }}>
      <Text style={{ color: "#fff", fontSize: 26, fontWeight: "700" }}>UI build {V} — shared value {api.kept()}</Text>
      <View style={{ flexDirection: "row", flexWrap: "wrap", gap: 12 }}>{items.map((c, i) => <Card title={c.title} i={i} />)}</View>
    </View>
  ));
  return () => api.setUi(null);
}
