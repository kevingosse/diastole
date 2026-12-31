import type { App, Task } from "./app.host";

type Mutable<T> = { -readonly [K in keyof T]: T[K] };

export default function (app: Mutable<App>) {
  let count = 100;
  return {
    moveTask(id: string, columnId: string, beforeId?: string) {
      const task = app.tasks.find((t: Task) => t.id === id);
      if (!task || id === beforeId) return;
      const rest = app.tasks.filter((t: Task) => t.id !== id), at = beforeId ? rest.findIndex((t: Task) => t.id === beforeId) : -1;
      rest.splice(at < 0 ? rest.length : at, 0, { ...task, columnId });
      app.tasks = rest;
    },
    async addTask(columnId: string, title: string) {
      await new Promise((done) => setTimeout(done, 150));
      const id = `t${++count}`;
      app.tasks.push({ id, columnId, title, notes: "", labels: [], ownerId: null, due: null, stepsDone: 0, steps: 0 });
      return id;
    },
    changeTask(id: string, changes: Partial<Task>) { Object.assign(app.tasks.find((t: Task) => t.id === id) ?? {}, changes); },
    deleteTask(id: string) { app.tasks = app.tasks.filter((t: Task) => t.id !== id); },
  };
}
