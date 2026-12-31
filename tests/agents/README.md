# Trials with agents

Diastole is only worth something if agents write good UIs with it, although they've never seen it. So we try that: an agent gets a running app, a user's wish and our tools, and nothing else.

```
node tests/agents/start.mjs vitals C:\\somewhere\\trial1
```

prints what to tell the agent. There are four apps:

| App | The user wants | What it needs |
|---|---|---|
| `player` | a turntable for their music | a real app with working commands, motion that follows data, dragging in a circle |
| `vitals` | mission control for their PC | live charts, a long table, commands that fail |
| `board` | a task board for a team | drag and drop, editing, lists that make room |
| `home` | a panel for a smart home | many kinds of controls, day and night, large targets |

**A trial counts as passed** if, without help from anybody:

1. The UI is in the running app, drawn by our engine, and `diastole check` finds no errors.
2. Everything the user asked for works. Somebody tries it, and doesn't rely on the agent's report.
3. It looks the same in the web view and in the engine.
4. It costs nothing while nothing moves.

What the agents stumbled over is at least as useful as the result.
