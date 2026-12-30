import { mount, signal, Text, View } from "nsh";
import { Window } from "nsh/desktop";
import { Extensions } from "nsh/extensions";
import { readFile, writeFile, readdir } from "fs/promises";

const DIR = "C:/path/to/nsh/pkgsf", LOG = "C:/path/to/nsh/fault-log.json";
const ui = signal<{ render: () => any } | null>(null);
const alive = signal(0);
const kept = signal(1000);
setInterval(() => alive.update((n) => n + 1), 100);
const api = { alive, kept, setUi: (f: (() => any) | null) => ui.set(f ? { render: f } : null) };

async function run() {
  await Extensions.activate(api);
  const files = (await readdir(DIR)).filter((f) => f.endsWith(".nshpkg")).sort((a, b) => parseInt(a) - parseInt(b));
  const rows: unknown[] = [];
  await new Promise((r) => setTimeout(r, 2500));
  for (const f of files) {
    const bytes = await readFile(DIR + "/" + f);
    const t0 = performance.now();
    let ok = false, error = "";
    try { const r = await Extensions.install(bytes); ok = r.ok; error = String(r.error ?? ""); } catch (e) { error = String(e); }
    const ms = performance.now() - t0;
    kept.update((k) => k + 1);
    const row: any = { f, ok, error, ms: Math.round(ms * 1000) / 1000, uiSet: !!ui(), alive: alive() }; rows.push(row); setTimeout(() => { row.aliveLater = alive(); row.uiLater = !!ui(); writeFile(LOG, JSON.stringify(rows)); }, 1200);
    await writeFile(LOG, JSON.stringify(rows));
    await new Promise((r) => setTimeout(r, 1500));
  }
}

function App() {
  return (
    <View style={{ flex: 1, backgroundColor: "#101216" }}>
      <Text style={{ color: "#8b949e", padding: 8 }}>host alive for {alive()} ticks, shared value {kept()}</Text>
      {ui() ? ui()!.render() : null}
    </View>
  );
}
mount(() => <Window id="main"><App /></Window>);
run();
