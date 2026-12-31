import { createMotion, mount, Text, View } from "nsh";
import { Window } from "nsh/desktop";
function Card(props: { i: number }) {
  const i = props.i, glow = createMotion({ initial: { opacity: 0.2 } }), bar = createMotion({ initial: { scaleX: 0.1 } });
  glow.play({ duration: 1600, delay: (i * 37) % 1600, iterations: "infinite", direction: "alternate", easing: "easeInOut", keyframes: { opacity: [0.2, 1] } });
  bar.play({ duration: 2100, delay: (i * 53) % 2100, iterations: "infinite", direction: "alternate", easing: "easeInOut", keyframes: { scaleX: [0.1, 0.9] } });
  return (
    <View style={{ height: 44 }}>
      <View style={{ position: "absolute", top: 0, left: 0, right: 0, bottom: 0, borderRadius: 8, boxShadow: "0 4px 18px #5b8cffb0", opacity: glow.opacity }} />
      <View style={{ flex: 1, borderRadius: 8, borderWidth: 1, borderColor: "#353a47", backgroundImage: "linear-gradient(#242833,#1a1d25)", padding: 7 }}>
        <Text style={{ fontSize: 10, color: "#dfe3ec" }}>cpu {((i * 7.3) % 100).toFixed(1)}%</Text>
        <View style={{ height: 6, borderRadius: 3, backgroundColor: "#10121a", marginTop: 6, overflow: "hidden" }}>
          <View style={{ height: 6, borderRadius: 3, backgroundImage: "linear-gradient(90deg,#5b8cff,#b05bff)", transformOrigin: "left", transform: bar.transform }} />
        </View>
      </View>
    </View>
  );
}
const cards = Array.from({ length: 300 }, (_, i) => i);
mount(() => (
  <Window id="main" title="NshStress">
    <View style={{ flex: 1, backgroundImage: "linear-gradient(#14161c,#0c0d11)", display: "grid", gridTemplateColumns: "repeat(20, 1fr)", gap: 8, padding: 12, alignContent: "flex-start", overflow: "hidden" }}>
      {cards.map((i) => <Card i={i} />)}
    </View>
  </Window>
));
