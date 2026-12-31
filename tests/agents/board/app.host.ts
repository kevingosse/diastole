export interface Person {
  id: string;
  name: string;
  /** 0-360 */
  hue: number;
}

export interface Column {
  id: string;
  title: string;
  /** How many tasks it should hold at most. 0: any number. */
  limit: number;
}

export interface Task {
  id: string;
  columnId: string;
  title: string;
  notes: string;
  labels: string[];
  ownerId: string | null;
  /** Like 2026-12-31. */
  due: string | null;
  stepsDone: number;
  steps: number;
}

/** The running app: a team's task board. */
export interface App {
  readonly title: string;
  /** Like 2026-12-31. */
  readonly today: string;
  readonly people: Person[];
  readonly columns: Column[];
  /** Tasks of the same column are in the order in which they appear there. */
  readonly tasks: Task[];
  /** Puts a task before another one, or at the end of the column. */
  moveTask(id: string, columnId: string, beforeId?: string): void;
  /** Returns the new task's id. */
  addTask(columnId: string, title: string): Promise<string>;
  changeTask(id: string, changes: { title?: string; notes?: string; labels?: string[]; ownerId?: string | null; due?: string | null }): void;
  deleteTask(id: string): void;
}
