# Linux

Notes on the Linux version. It's an experiment: it works, but only in tests so far. The section "State" is enough to go on from here.

## State

Written 2026-12-30, 23:20. On the 31st all tests ran again, with the core that's now written in Blood: 48 of the core, 12 with hand-written UIs, 10 with the kit's UIs, 62 of the kit. All of them passed. Median of 100 swaps: 304 and 285 ms.

**Works**: the whole web view version. Runtime library, demo app, preview program, all tests. `parent` is a GTK 4 widget, the web view is WebKitGTK 6.0.

| What | How I know |
|---|---|
| Portable core (`runtime/src/core`) | `dia-core-tests`: 45 of 45 pass, built with gcc 15.2 and with Clang 21.1.8, no warnings |
| Runtime library (`runtime/src/linux`), demo app (`demo/player/main_gtk.cpp`), preview program (`runtime/preview/linux.cpp`) | `run.mjs --backend web`: **11 of 11 pass**. `run.mjs --backend kit`: **8 of 8 pass**. `control-pipe` fails in some full runs, see below |
| The kit | its own tests (`npm test` in `kit`): **55 of 55 pass**. 13 of them need the preview program |
| The swap | Every picture of the window recorded during 16 swaps and rollbacks (at 22:55, before the last changes): only the old UI and the new one are ever visible, never the background. The first visible picture of a new UI is identical to its settled one (0 pixels differ, 16 of 16, UIs without an opening animation) |
| `runtime/src/posix/socket_server.cpp` | Built and used as it was, nothing had to be fixed |
| Engine core in Blood (`engine/core`) | `blood check` and `blood test` pass on Linux: 174 tests in 6 packages. `blood build --emit cdylib` makes a `.so` of 2.2 MB that only needs libc and libm |

**Also tried, by hand:**

- Real compositors without a screen, with GTK's Vulkan renderer: Weston 14.0.2 and GNOME's mutter 50.1. The app starts, swaps (about 345 ms), rolls back, plays and captures. No mouse or keyboard there.
- X11 (Xvfb with openbox): the app starts, swaps and gets the mouse. What another program drags over the page is refused, dragging inside of the page works.
- After a swap, the keyboard and the text typed so far are in the same field of the new UI. The reserved key (Ctrl+Shift+F12) brings the last UI back.
- A desktop setting for text of 150 %: the page gets 800 x 533 CSS pixels in a window of 1200 x 800.

**Not tried yet:**

- A real graphics card. Everything was drawn by the processor (Mesa's llvmpipe), so the numbers for playing say nothing about a real PC.
- A real desktop with a person in front of it (GNOME, KDE), several monitors, a scale that changes while the app runs.
- Input methods, screen readers, touch, and copying between the page and other programs.
- Zoom with two fingers and with Ctrl and the wheel. The first is switched off in the code, but nothing here can make such events.
- Other distributions. All of this is Ubuntu 26.04 with WebKitGTK 2.52.6 and GTK 4.22.4. CMake asks for WebKitGTK 2.46, which is a guess.
- `engine/win` and the rest of our own engine. Only what the section about it says was checked.

**Next**: the list "What is still missing" below, from the top.

### Results of the scenarios, 2026-12-30

| Scenario | Hand-written UIs (`web`) | The kit's UIs (`kit`) |
|---|---|---|
| core | 45 tests | |
| sandbox | 49 attempts with a result and 19 silent ones, all blocked. Nothing arrived at the listener | |
| closing | 42 to 115 ms, also with a stuck UI. In an earlier run once 369 ms | 30 to 51 ms |
| hundred-swaps | median 452 ms, p95 888, slowest 1084, with seven other tests running. 193 clicks in between, none lost. All processes: 341 MB before, 368 after | median 309 ms, p95 428, slowest 620. 124 clicks. 345 MB, 367 after |
| usage | idle 1.1 % of one core, minimized 0.5 %, playing 322 % (llvmpipe), 257 MB | 1.7 %, 1.1 %, 281 %, 195 MB |
| crash-and-restart | the last good UI is back after 1166 ms | 713 ms |
| control-pipe | passes alone (5 of 5). In a full run it sometimes fails | the same |
| broken-uis, two-at-once | pass | pass |
| dialogs, preview-driver | pass | |
| title-bar | | pass |

`control-pipe` failed in 2 of 8 full runs (one of four with each kind of UI): it wants more than 30 frames per second, and got 27.8 and 26.5 while seven other tests ran. Alone, the app draws 57 to 61. Everything is drawn by the processor here, so with a graphics card this should go away, but nobody has seen that yet.

What I changed in the tests: patterns accept WebKit's error texts, `escapes` puts its `content: url()` on an element of its own (WebKit shows nothing in place of a blocked one, and the page was rightly called blank), `usage` waits 6 s instead of 2 s outside of Windows (WebKit fades its scrollbars out during seconds 2 to 5, which counts as work).

## What `parent` can be on Linux

**Decision: a GTK 4 `GtkWidget*`** (a window, box, overlay, fixed, or anything with an empty `child` property). It works under Wayland and X11, and its web view comes with the distribution and gets security updates there: Ubuntu 24.04 and 26.04 both have WebKitGTK 2.52.6. In the table below, only the first row has been tried.

Linux has no counterpart to an `HWND` or `NSView*`: something that every toolkit has and that takes children from anybody. Under X11 there is one, the `Window`. Wayland has nothing like it across programs, and inside of a program only the `wl_subsurface`, which never gets the keyboard ("A sub-surface never has the keyboard focus of any seat", wayland.xml 1.24.0).

| `parent` | Which apps | Web view | Our own engine, later |
|---|---|---|---|
| **GTK 4 `GtkWidget*`** | GTK 4 and libadwaita. Wayland and X11 | WebKitGTK 6.0. **This is done** | A widget that shows our pictures: `GdkDmabufTextureBuilder` and `GtkGraphicsOffload`, both since GTK 4.14 |
| GTK 3 `GtkWidget*` | GTK 3 apps; wxWidgets 3.2 is built on GTK 3 in Ubuntu 26.04 | WebKitGTK 4.1, which has the same version (2.52.6). Needs a second library: GTK 4 stops the program when it finds GTK 3 in it ("Using GTK 2/3 and GTK 4 in the same process is not supported", libgtk-4.so 4.22.4) | A second widget class |
| `wl_surface*` with its `wl_display*` | Qt, SDL 3, GLFW and everything else under Wayland. All of them hand it out (see below) | Only with WPE WebKit: a `WPEView` of our own gets each picture as a DMA-BUF (`render_buffer`) and puts it into a `wl_subsurface`. The app has to pass on the keyboard, and pop-ups of `<select>` have to be drawn by us | A `wl_subsurface` with a Vulkan swapchain. Same work for the keyboard |
| X11 `Window` | Qt, SDL 3, GLFW under X11 or XWayland | As above, or WebKitGTK 4.1 in a `GtkPlug` (GTK 3 only, and "can only be used on a GdkX11Display") | A child window, like on Windows |
| `NULL` | Every app, also those without a toolkit | A window of our own with WebKitGTK inside, on a thread of our own | The same |

What the toolkits hand out, looked up on 2026-12-30:

- Qt 6.12.1: `QWindow::winId()` is the `wl_surface*` under Wayland (qwaylandwindow.cpp). The other way around doesn't work there: `QWindow::fromWinId()` returns null, because the Wayland plugin doesn't have the capability `ForeignWindows` (qwindow.cpp, qwaylandintegration.cpp). So a Qt app can't take a foreign window in, but it can hand out its own.
- SDL 3: `SDL_PROP_WINDOW_WAYLAND_SURFACE_POINTER`, `..._DISPLAY_POINTER`, `SDL_PROP_WINDOW_X11_WINDOW_NUMBER`.
- GLFW 3.5.1: `glfwGetWaylandWindow` (`wl_surface*`), `glfwGetX11Window`.
- GTK 4: `gdk_wayland_surface_get_wl_surface`. Foreign windows are gone ("Native and foreign subwindows are no longer supported", GTK's guide for the change from 3 to 4).

About WPE WebKit: since 2.54 its new interface WPEPlatform is "the default and recommended API", and the old one with libwpe is only kept for existing devices (wpewebkit.org, FAQ). It isn't in Ubuntu 26.04 at all. Debian has 2.54 in testing and unstable only (13 has 2.48.3), Arch has 2.54.6. So today an app for Ubuntu would have to bring its own WebKit along, and the security updates with it.

**Recommendation**

1. Web view: stay with GTK 4. If somebody needs it, add `NULL` (a window of our own) next: small, works for every app, and needs no new dependency.
2. Our own engine: draw with Vulkan into pictures that belong to nobody, and hand them over in two ways, as DMA-BUF textures in a GTK 4 widget and as a `wl_subsurface` or X11 child window for Qt, SDL and GLFW. The engine can do what the web view can't, because it doesn't bring a toolkit along.
3. Don't build on WPE before the distributions have it.

`parent` alone doesn't say what it is. For a second kind, `dia_view_config` needs a field like `parent_kind`, with 0 for the GTK 4 widget.

## The engine on Linux: what it would take

Counted on `macos` at 152af56. "Windows lines" are those with a type or a function of Windows in them.

**Already portable, checked here:**

- `engine/core` (Blood): all 174 tests pass.
- **All shaders** (`engine/win/shaders`, 1278 lines of HLSL): the 12 entry points compile unchanged to SPIR-V for Vulkan 1.1 with glslang 16.2 (`glslangValidator -D -V`), and `spirv-val` accepts them. They need storage buffers and `dualSrcBlend`. They haven't been run.
- `engine/script/canvas.cpp`, `script.cpp`, `engine/host/document.cpp`, `engine/win/contrast.cpp`, `sheet.cpp` and QuickJS-ng 0.19.0 compile with gcc 15.2 as they are.

**Needs a counterpart.** The sizes on the right are estimates, all others are counted:

| Windows | Lines, `.cpp` and `.h` | On Linux | About |
|---|---|---|---|
| `win/renderer`, `gpu`, `atlas`, `pool`, `timer` | 1769, of which 149 Windows lines | Vulkan 1.1. Most of it decides what to draw and could be shared, if Direct3D's part moved behind a small interface first | 900 with that interface, 2200 without |
| `win/device` | 147 | Vulkan instance, device, queue, memory; what happens when the graphics card goes away | 350 |
| `win/window` | 188 | GTK: pictures as DMA-BUF textures in the widget. Others: swapchain in a `wl_subsurface` or X11 child window | 200 each |
| `win/fonts` | 469 | Fontconfig finds the file, FreeType reads the measures | 350 |
| `win/shaper` | 317 | HarfBuzz. Splitting text into runs stays our work | 250 |
| `win/glyphs`, `win/outline` | 230 | FreeType: `FT_Render_Glyph`, `FT_Outline_Decompose` | 200 |
| `win/color_glyph` | 503 | FreeType's functions for COLR version 1, and pictures in fonts (PNG) | 400 |
| `win/images` | 199 | libpng, libjpeg-turbo, libwebp, or gdk-pixbuf | 250 |
| `win/unicode` | 165 | The tables of characters are portable. The list of Windows's fonts isn't needed, Fontconfig chooses | 30 |
| `host/view_win.cpp` | 841, 16 % Windows lines | A widget with event controllers, `GtkIMMulticontext`, cursors, frame clock, clipboard. The engine's thread, its frames and pictures aren't about Windows and could be shared | 400 with a shared part, 800 without |
| `host/keys_win` | 165 | GDK's key values and codes to the DOM's names | 170 |
| `script/thread_win.cpp` | 129 | pthread with our stack size, a signal that wakes up on time, a heap of its own, the user's locale | 170 |
| `runtime/src/win/engine_surface` | 203 | The same around the widget | 200 |
| `win/com.h` | 56 | Nothing | 0 |

So about 3900 to 5600 lines for GTK apps (5381 on Windows), a third to a half of them for the graphics, and 200 more for Qt, SDL and GLFW. Text is the risk, not the size: on Windows the engine looks like Chromium because both ask DirectWrite. On Linux, Chromium draws text with FreeType and Skia and takes hinting and smoothing from Fontconfig's settings, so the comparison has to be made again with Chromium for Linux.

`wchar_t` has 32 bits on Linux. `fonts`, `shaper` and `unicode` pass UTF-16 around as `wchar_t`; a shared part would need `char16_t`.

## What is still missing

To call Linux supported, in this order:

1. Trying it on a real PC with GNOME and one with KDE: graphics card, several monitors, touchpad, an input method, a screen reader. Nothing here can replace that, and it decides how much of the rest there is.
2. A machine that builds and runs `run.mjs` and the kit's tests for every commit. All of it works without a screen already, so any Linux machine with the packages below will do.
3. Setting `LD_PRELOAD` in `tests/runtime/lib/system.mjs` (`pokes`), like the Mac version does. Then nobody has to know about it. `leftBehind` there should also look at WebKit's processes.
4. `docs/architecture.md`, the README and the comment on `parent` in `diastole.h` don't speak of Linux yet.
5. `kit/src/pipe.mjs` and `tests/runtime/lib/system.mjs` look into `~/.local/share` even if `XDG_DATA_HOME` says something else, and the runtime follows `XDG_DATA_HOME`. Apps in Flatpak or Snap have a data folder of their own, so the kit doesn't find them at all.
6. A package for the library (pkg-config file, version in its name), and a look at Debian 13 and Fedora.
7. `parent == NULL` for apps without GTK, if somebody wants it.
8. Our own engine: about 3900 to 5600 lines, see above.

Known faults, all in WebKitGTK 2.52.6 or GTK 4.22.4:

- A UI without any text or picture takes 2.5 s until it is shown: WebKit has no `first-paint` entry for `kWebAfterPaint` to wait for.
- When a page drags something of its own, `dragend` never comes unless the script sets `effectAllowed` to a single action, like "move". WebKit hands all actions at once to `gdk_drop_finish`, which refuses that.
- `capture` of a minimized app leaves out `backdrop-filter` and perspective.

## Setting everything up again

**1. A distribution** with nothing of its own on the screen. In any Ubuntu 26.04 with a separate user, go on with the packages. This is how `diastole-linux` was made, piece by piece on 2026-12-30. Nobody has gone through these lines in one go yet.

On Windows, with `ubuntu-base-26.04.1-base-amd64.tar.gz` from cdimages.ubuntu.com (SHA-256 `a496a960472ce474a59590b8987d3a1135d3cbef1991f3b1abe8cacfea8bf85a`):

```sh
wsl --import diastole-linux <a new folder> ubuntu-base-26.04.1-base-amd64.tar.gz --version 2
wsl -d diastole-linux -u root
```

Then, as root in there:

```sh
useradd -m -s /bin/bash -u 1000 dia
install -d -m 700 -o dia -g dia /home/dia/run

cat > /etc/wsl.conf <<'END'
[user]
default=dia
[interop]
appendWindowsPath=false
[boot]
command=/usr/local/sbin/no-wslg
END

cat > /usr/local/sbin/no-wslg <<'END'
#!/bin/sh
# No window of this distribution may ever get onto the Windows desktop: take the sockets of WSLg away.
for m in $(cut -d" " -f2 /proc/mounts | grep -E "^/mnt/wslg|^/tmp/.X11-unix" | sort -r); do umount -l "$m"; done
rm -rf /mnt/wslg/runtime-dir /tmp/.X11-unix; mkdir -m 1777 /tmp/.X11-unix
END
chmod +x /usr/local/sbin/no-wslg
```

This matters: WSLg puts a socket called `wayland-0` into `XDG_RUNTIME_DIR`, and GTK uses that name even if `WAYLAND_DISPLAY` isn't set. `wsl --terminate diastole-linux` makes the file count (never `--shutdown`, that ends all distributions). From then on, begin every shell with:

```sh
unset DISPLAY WAYLAND_DISPLAY PULSE_SERVER; export XDG_RUNTIME_DIR=/home/dia/run
```

**2. Packages**, as root:

```sh
apt-get update
# to build and to test
apt-get install -y --no-install-recommends ca-certificates curl xz-utils build-essential g++ clang cmake ninja-build pkg-config \
  git python3 file rsync procps nodejs npm libwebkitgtk-6.0-dev libgtk-4-dev libwayland-dev libwayland-bin wayland-protocols \
  libxkbcommon-dev xkb-data dbus libgl1-mesa-dri libegl1 libgles2 libgbm1 mesa-vulkan-drivers bubblewrap xdg-dbus-proxy \
  fonts-dejavu-core fonts-noto-core fonts-noto-color-emoji fonts-liberation adwaita-icon-theme
# only for what was tried by hand: compositors, X11, dragging, shaders
apt-get install -y --no-install-recommends weston mutter dbus-x11 xvfb xauth openbox xdotool x11-utils x11-apps imagemagick \
  python3-gi gir1.2-gtk-4.0 glslang-tools spirv-tools
```

**3. Building**, as `dia`. Sources are copied to the Linux file system before every build (Windows's drives are slow from there, and `kit/node_modules` has programs for one system only):

```sh
rsync -a --delete --exclude .git --exclude node_modules --exclude /build --exclude '/toolchain/*/' <working copy>/ ~/src/
cd ~/src/kit && npm ci
cmake -S ~/src -B ~/build -G Ninja -DCMAKE_BUILD_TYPE=Release && cmake --build ~/build -j 10
```

With Clang: another folder and `-DCMAKE_CXX_COMPILER=clang++`. A clone on Linux itself can use `./build.sh`, like on macOS (not tried).

**4. Tests.** The library gives the demo app a display that nobody sees, and lets the scripts click (`tests/runtime/native/poke_linux.cpp`). No compositor is needed:

```sh
cd ~/src && LD_PRELOAD=~/build/bin/libdia-poke.so node tests/runtime/run.mjs --bin ~/build/bin --backend web
cd ~/src && LD_PRELOAD=~/build/bin/libdia-poke.so node tests/runtime/run.mjs --bin ~/build/bin --backend kit
ln -s ~/build ~/src/build; cd ~/src/kit && npm test      # these want the build next to kit/
```

The preview program needs nothing at all: `~/build/bin/diastole-preview` always brings its own display along (`runtime/preview/linux_display.cpp`).

**5. The demo app in a real compositor** without a screen:

```sh
export LIBGL_ALWAYS_SOFTWARE=1 GDK_BACKEND=wayland WAYLAND_DISPLAY=dia-weston
weston --backend=headless --renderer=gl --width=1600 --height=1100 --socket=dia-weston --idle-time=0 --debug &
~/build/bin/diastole-player --data ~/data1 &
sleep 3; weston-screenshooter      # writes a picture of the whole screen
```

`mutter --headless --wayland --no-x11 --virtual-monitor 1600x1100 --wayland-display=dia-mutter` in a `dbus-run-session` does the same for GNOME. For X11: `Xvfb :47 -screen 0 1700x1000x24 -nolisten tcp &`, then `DISPLAY=:47 GDK_BACKEND=x11`, `openbox &` and the app. `xdotool` moves the mouse there.

**6. The engine's core.** `blood-0.0.27-linux-x86_64.tar.gz` from github.com/anomalyco/blood, release v0.0.27 (SHA-256 `cf8ed8424b7a6bf28425c3464ba9f4d4c005bd0a3c424a14df612ece0e28878a`), unpacked into `~/tc/blood`:

```sh
export PATH=~/tc/blood:$PATH BLOOD_CC=/usr/bin/clang BLOOD_JOBS=6
cd ~/src/engine/core && for p in dom vector css layout paint engine; do blood test $p; done
cd engine && blood build --release --emit cdylib -o ~/libdiastole_engine.so --emit-header ~/diastole_engine.h
```

The shaders, for each entry point: `glslangValidator -D -V --target-env vulkan1.1 --auto-map-locations --auto-map-bindings -S frag -e ps_main --source-entrypoint ps_main -o ps_main.spv frame.hlsl`, then `spirv-val --target-env vulkan1.1 ps_main.spv`.

## Findings

- **`nosniff` needs a `Content-Type` header.** `webkit_uri_scheme_response_set_content_type()` alone isn't enough: with `X-Content-Type-Options: nosniff`, WebKit refuses every script and style sheet whose response has no such header.
- **WebKitGTK zooms pages by the DPI for text** (`refreshInternalScaling` in WebKitWebViewBase.cpp, 2.52.6). It takes `gtk-xft-dpi`, which is how the desktop's setting for larger text arrives. If that isn't set, it takes the first monitor's physical DPI, so pages would be 1.6 times as large on a 14" full HD laptop without a desktop's settings. The runtime sets GTK's own default (96) in that case.
- **WebKitGTK knows whole scales only** (`gtk_widget_get_scale_factor`): at 150 % it draws the page at 200 % and GTK makes it smaller.
- **A stuck page outlives its app by 10 s** if the app is killed. WebKit's own watchdog then ends it (`crashAfter10Seconds` in WebProcess.cpp). If the app closes in good order, it's gone at once.
- **Clang with libstdc++ needs complete types earlier than the others.** `Json`'s constructors moved behind `JsonMember` for that.
- Tests: `exit()` waits for stdin's lock. A thread that waits in `std::getline(std::cin)` holds it, so read with `read(0, ...)`.
- **GTK 4.22 loses a double click that comes right after a click somewhere else** (within the 400 ms of its double click time). `gtk_gesture_click_begin` ends the old series, and that forgets which button is down, so the next press starts at 1 again. The tests wait 450 ms before a double click, as people do.
- **WebKitGTK scrolls 2.5 times as far as the event says** (`gtkScrollDeltaMultiplier` in WebKitWebViewBase.cpp). The preview divides by it, so that `scroll 120` means 120 pixels on every system.
- **A key that comes right after a click overtakes it.** WebKit queues mouse events until the page has answered, but not keys. The test library waits 50 ms after a click.
- **The search for blank UIs took a `<script>` element for content.** With the UI's own script in the page, a UI that went blank wasn't noticed (`kit/web/main.js`, fixed for all systems).
- `run.mjs` can't see processes left behind by WebKit on Linux, because their command lines don't name the test's folder. Looked up by hand 11 s after a run: none.
- **WebKitGTK takes drops from other programs**, and reads what is being dragged as soon as it enters the page. The runtime refuses them before WebKit's own handler sees them (`change_input` in web_page.cpp). GTK asks the newest controller first, and `gdk_drop_get_drag` tells the app's own drags from the others.
- **`webkit_web_view_get_snapshot` isn't what is on the screen.** It paints the page again, without `backdrop-filter` and without perspective. `capture` takes GTK's own drawing of the widget instead: identical to the preview's picture (0 of 960,000 pixels differ on a page full of effects).
