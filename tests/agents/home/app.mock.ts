import type { App, Blind, Device, Light, Lock, Thermostat } from "./app.host";

type Mutable<T> = { -readonly [K in keyof T]: T[K] };

export default function (app: Mutable<App>) {
  const device = <T extends Device>(id: string) => app.devices.find((d: Device) => d.id === id) as T;
  let last = 0;
  return {
    setLight(id: string, changes: Partial<Light>) { Object.assign(device<Light>(id), changes); app.activeSceneId = null; },
    setThermostat(id: string, changes: Partial<Thermostat>) { Object.assign(device<Thermostat>(id), changes); },
    setBlind(id: string, target: number) { device<Blind>(id).target = target; app.activeSceneId = null; },
    async setLock(id: string, locked: boolean) {
      await new Promise((done) => setTimeout(done, 900));
      if (id === "garage-door" && locked) throw new Error("the garage door is open");
      device<Lock>(id).locked = locked;
    },
    startScene(id: string) {
      const level = { evening: 0.35, movie: 0.08, morning: 0.9, away: 0 }[id] ?? 0.5;
      for (const d of app.devices) {
        if (d.kind === "light") { d.on = level > 0; if (level > 0) d.level = level; d.coldness = id === "morning" ? 0.8 : 0.15; }
        if (d.kind === "blind") d.target = id === "morning" ? 1 : 0;
      }
      app.activeSceneId = id;
    },
    frame(_: App, t: number) {
      const passed = t - last;
      last = t;
      for (const d of app.devices) if (d.kind === "blind" && d.open !== d.target) d.open = Math.abs(d.target - d.open) < 0.02 ? d.target : d.open + Math.sign(d.target - d.open) * passed * 0.4;
      if (app.usage[0]) return;
      for (let i = 0; i < 87; i++) {
        const hour = i / 4, bump = (at: number, wide: number) => Math.exp(-(((hour - at) / wide) ** 2));
        app.usage[i] = Math.round(210 + 60 * Math.sin(i * 1.7) ** 2 + 1900 * bump(7.5, 0.8) + 900 * bump(13, 0.6) + 2700 * bump(19, 1.1));
        app.solar[i] = Math.round(3400 * bump(12.5, 2.1) * (0.8 + 0.2 * Math.sin(i * 2.3)));
      }
    },
  };
}
