export interface Process {
  pid: number;
  name: string;
  user: string;
  /** Share of one core: 1.5 means one and a half cores. */
  cpu: number;
  memoryMb: number;
  threads: number;
  status: "running" | "sleeping" | "stuck";
}

export interface Disk {
  name: string;
  kind: "ssd" | "hdd" | "network";
  usedGb: number;
  totalGb: number;
}

export interface Alert {
  id: string;
  level: "info" | "warning" | "critical";
  text: string;
  ageSec: number;
}

/** The running app: watches this computer. */
export interface App {
  readonly host: { name: string; os: string; uptimeSec: number; memoryTotalMb: number };
  readonly memoryUsedMb: number;
  readonly processes: Process[];
  readonly disks: Disk[];
  readonly alerts: Alert[];
  /** Seconds between two measurements. */
  readonly refreshSec: 1 | 2 | 5 | 10;
  /** Load of the whole computer, 0..1, oldest first. @length 120 */
  readonly cpuHistory: Float32Array;
  /** Load of every core right now, 0..1. @length 16 */
  readonly cores: Float32Array;
  /** Megabytes per second, oldest first. @length 120 */
  readonly received: Float32Array;
  /** Megabytes per second, oldest first. @length 120 */
  readonly sent: Float32Array;
  setRefresh(seconds: 1 | 2 | 5 | 10): void;
  /** Fails if the process belongs to the system. */
  endProcess(pid: number): Promise<void>;
  dismissAlert(id: string): void;
}
