import type { Alert, App, Process } from "./app.host";

type Mutable<T> = { -readonly [K in keyof T]: T[K] };

export default function (app: Mutable<App>) {
  const wave = (t: number, i: number) => 0.5 + 0.5 * Math.sin(t * (0.6 + i * 0.13) + i * 2.1);
  const push = (values: Float32Array, value: number) => { values.copyWithin(0, 1); values[values.length - 1] = value; };
  let last = -1;
  return {
    setRefresh(seconds: 1 | 2 | 5 | 10) { app.refreshSec = seconds; },
    async endProcess(pid: number) {
      await new Promise((done) => setTimeout(done, 400));
      const found = app.processes.find((p: Process) => p.pid === pid);
      if (!found) throw new Error("it has ended already");
      if (found.user === "SYSTEM") throw new Error(`${found.name} belongs to the system`);
      app.processes = app.processes.filter((p: Process) => p.pid !== pid);
    },
    dismissAlert(id: string) { app.alerts = app.alerts.filter((a: Alert) => a.id !== id); },
    frame(_: App, t: number) {
      const step = Math.floor(t * 4);
      if (last < 0) for (let i = 0; i < 120; i++) { app.cpuHistory[i] = 0.2 + 0.3 * wave(i / 6, 1); app.received[i] = 14 * wave(i / 5, 2) ** 3; app.sent[i] = 5 * wave(i / 4, 3) ** 3; }
      if (step === last) return;
      last = step;
      let sum = 0;
      for (let i = 0; i < 16; i++) sum += app.cores[i] = Math.min(1, 0.08 + 0.85 * wave(t, i) ** 2);
      push(app.cpuHistory, sum / 16);
      push(app.received, 14 * wave(t, 2) ** 3);
      push(app.sent, 5 * wave(t, 3) ** 3);
      if (step % 8 === 0) for (const p of app.processes) p.cpu = Math.max(0, Math.round((p.cpu + (wave(t, p.pid) - 0.5) * 0.08) * 1000) / 1000);
    },
  };
}
