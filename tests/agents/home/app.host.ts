export interface Room {
  id: string;
  name: string;
  /** Celsius */
  temperature: number;
  /** 0..1 */
  humidity: number;
}

interface Thing { id: string; roomId: string; name: string }
export interface Light extends Thing {
  kind: "light";
  on: boolean;
  /** 0..1, kept while it's off */
  level: number;
  /** 0 is warm like a candle, 1 is cold like daylight */
  coldness: number;
}
export interface Thermostat extends Thing {
  kind: "thermostat";
  mode: "heat" | "cool" | "off";
  /** Celsius, 5 to 30 in steps of 0.5 */
  target: number;
}
export interface Blind extends Thing {
  kind: "blind";
  /** 0 closed, 1 open. Follows `target` slowly, because it has a motor. */
  open: number;
  target: number;
}
export interface Lock extends Thing {
  kind: "lock";
  locked: boolean;
  /** 0..1 */
  battery: number;
}
export type Device = Light | Thermostat | Blind | Lock;

export interface Scene {
  id: string;
  name: string;
  /** 0-360 */
  hue: number;
}

/** The running app: a home and everything in it that can be switched. */
export interface App {
  readonly family: string;
  /** Like 21:40. */
  readonly time: string;
  readonly rooms: Room[];
  readonly devices: Device[];
  readonly scenes: Scene[];
  readonly activeSceneId: string | null;
  /** Watts used by the house, one value for every quarter of an hour since midnight. 0 for what's still to come. @length 96 */
  readonly usage: Float32Array;
  /** Watts from the roof, the same way. @length 96 */
  readonly solar: Float32Array;
  setLight(id: string, changes: { on?: boolean; level?: number; coldness?: number }): void;
  setThermostat(id: string, changes: { mode?: "heat" | "cool" | "off"; target?: number }): void;
  setBlind(id: string, target: number): void;
  /** Takes about a second. Fails if the door is open. */
  setLock(id: string, locked: boolean): Promise<void>;
  startScene(id: string): void;
}
