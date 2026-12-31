# macOS

Notes on the macOS version. The system's web view (WKWebView) draws the UI. An engine of our own, like on Windows, doesn't exist here.

## State

Written 2026-12-31. It needs macOS 15 or newer and Apple silicon: the core is written in Blood, which has no compiler for Intel Macs.

**Works:** the runtime library, the demo app, the preview program, and the agent's tools. All 46 tests of the runtime and all 66 of the kit pass on GitHub's virtual Macs, with macOS 26 and macOS 15. Such a machine has three cores and no graphics card.

| | macOS 26 | macOS 15 |
|---|---|---|
| Swap of a small test UI, median of 30 | 190 to 254 ms | 190 to 219 ms |
| 100 swaps of the player in a row, while somebody clicks: median, slowest | 179 ms, 320 ms | 157 ms, 271 ms |
| Way back to the previous UI, median of 16 | 45 to 51 ms | 36 to 42 ms |
| Frames that showed anything but the old or the new UI, in 470 swaps | 0 | 0 |
| The player while music plays, at 60 fps: CPU of one core, private memory | 24.5%, 59 MB | 15.4%, 55 MB |

The memory belongs to four processes: the app (21 MB), the page (36 to 47 MB), and two that all pages of an app share (13 and 5 MB).

The tests also pass with a virtual screen that has the pixels of a Retina screen and 120 Hz, on both systems. UIs get their 120 frames per second, and the median of 100 swaps is 170 to 301 ms, depending on the run. While music plays, the player needs 35 to 64% of one core then, and 79 to 85 MB, for twice as many frames with four times the pixels.

**Never tried:** a real Mac. So nobody has used it with a real graphics card, with a trackpad's gestures, with VoiceOver or with an input method. The numbers above say nothing about how fast a real one is.

## What's different from Windows

**Every UI has a process of its own**, because each web view gets a data store that no other one shares, and that forgets everything.

**Who draws.** WebKit lets the graphics card draw a page's parts. The first work of a new process takes the card of a virtual Mac over half a second, and the whole screen stands still meanwhile. The page itself goes on for six frames, so a swap could show it with holes. Therefore:

- On a virtual Mac the processor draws. Swaps became four times faster that way.
- On a real one the graphics card does, and a new page has to deliver eight frames before it's shown. That costs 0.13 s at 60 Hz. Whether a real Mac needs it isn't known.
- The environment variable `DIASTOLE_DRAWING`, `cpu` or `gpu`, decides otherwise. Measure both once there's a real Mac.

**Covered windows.** WebKit stops drawing when other windows cover the app's, which is the normal case while an agent works. The runtime asks it to go on whenever somebody needs frames: for a new UI, a swap, a picture or a measurement.

**Pictures** of the running app and in the preview come from ScreenCaptureKit, because WebKit's own snapshots leave out blurred backgrounds. An app may do that with its own windows without asking the user. Checked with an app that has no permission, on both systems: its own window works, those of others are refused. macOS 26 refuses windows that are completely outside of the screens. That's why the preview's window lies behind the picture of the desktop.

**The way out of a UI is closed twice:** its own rules (a Content Security Policy) allow no network, and all of its connections go to a proxy that doesn't exist. WebKit still connected to the host of a link ahead of time, past both. The runtime turns that off.

**Clicks** wait in WebKit until the page has finished the one before. See step 7 in [how a swap works](architecture.md#how-a-swap-works).

## Undocumented functions of WebKit

The runtime uses some, always after asking whether they exist. `cmake -DDIASTOLE_APP_STORE=ON` leaves them out, for apps in the Mac App Store, which doesn't accept them.

| Function | What for | Without it |
|---|---|---|
| `_setEnabled:forFeature:` | No connections ahead of time, no question before the clipboard is read, more CSS on macOS 15, who draws | A link can still open a connection, though nothing is sent. On macOS 15, `field-sizing` and some other CSS don't work. |
| `_killWebContentProcessAndResetState` | Ends a page whose script is stuck | It goes on where nobody sees it, and the next UI may not start before it has ended |
| `_doAfterNextPresentationUpdate:` | The moment when a page is ready to be shown | Two frames, and then hoping |
| `_setWindowOcclusionDetectionEnabled:` | Covered windows | Pictures show what the page drew last |
| `_setDrawsBackground:` | The app's colour shows where the UI has none | White |
| `_webProcessIdentifier` and two more | CPU and memory of the UI | `perf` only knows the app's own |

Such a build was tried once, on macOS 26. Swaps show no wrong frame, and 29 of the 35 tests that ran in 15 minutes pass. These fail:

- UIs that flood the app with messages, that never stop, or that open dialogs for ever: they are replaced, but it can take over a minute until the next one starts.
- A covered window gets no frames, so nothing can be measured then.
- A link opens a connection.
- 100 swaps take longer than the test's two minutes, because on a virtual Mac the graphics card draws then. A real one may not mind.

So an app for the Mac App Store needs some more work: above all, another way to end a UI.

## Try it

```
./build.sh
node tests/runtime/run.mjs
cd kit && npm test
```

The tests need a screen of at least 1920 x 1080 points. On a virtual Mac, `build/bin/dia-screen 1920 1080` takes care of that. `build/bin/dia-screen 1920 1080 2 120 &` adds one like a MacBook's. Node.js should come from nodejs.org: Homebrew's version can't be packed into one program, which one of the kit's tests does.
