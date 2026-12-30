# More of Diastole in Blood

Working notes of the branch `blood`: what of Diastole's C++ can become Blood, and what already has. Written so that somebody else can go on from here.

## State

Written 2026-12-30, 23:55. Branch `macos` is merged up to its state of 23:20.

**The runtime's core is in Blood now, and the C++ one is deleted.** It decides everything: which UI is on screen, how it's replaced, what the app and a UI may say to each other, what is sent, what the tools hear. C++ is left with what touches the system.

| What | Where | Lines |
|---|---|---|
| The core: JSON, contract, packages, the app's data, library of UIs, session, tools' requests | `runtime/core/core` (Blood) | 3,150, and 210 of tests |
| Its C interface | `runtime/core/api` (Blood) | 330 |
| The C++ side: holds the lock, does what the core wants done, starts it again after a mistake | `runtime/src/core.h`, `core.cpp` | 530 |
| Deleted | `contract`, `control`, `library`, `session` and `store` in `runtime/src/core` | 2,700 |
| Still C++, because others need it, too | `json` (announcement, web surfaces, preview, tests), `package` (surfaces, preview), `sha256` (packages, the socket's name on macOS and Linux), `flood.h` (web pages, preview), `surface.h` | 980 |

`diastole.dll` needs `diastole_core.dll` next to it. `diastole.h`, the package format and the messages are as they were. So are the error texts.

**How it works.** The core never calls the host in the middle of its work. Every call from C++ tells it one thing (a message, a tick, a push), and at the end of the call it hands over a list of what is to be done ("effects": create a surface, send this text, wake me then). C++ does that after the call, when the core is free again. So nothing can come back in while the state is in use, and UIs are numbers, not pointers.

A swap takes two calls: the first one only shows the new UI. As soon as it's on screen, C++ calls in again (`arrived`), and only then the package is written to disk and the swap is reported. The order matters, see "A mistake" below.

**If there is a mistake in the core** (Blood calls it a trap: an index out of bounds, an overflow), only the session ends. C++ starts a new one, and the app's data are still there, because they live in a box of their own (`desk.blood`). For the new session it looks as if the app had crashed, so a UI that triggers the mistake every time is skipped. `core_survives_its_own_mistakes` in `session_tests.cpp` tries it.

**Threads.** `dia_set`, `dia_splice`, `dia_reply` and `dia_fail` read what they're given before they take the lock. The session holds it while it works, but not while it reads or writes a file or checks a package (`Unlocked` in `api.blood`).

### How I know that it works

| Check | Result |
|---|---|
| The old and the new code with the same inputs, good, damaged and random: 4 million JSON texts, 3 million paths, 6 million values, calls and contracts, 750,000 packages, 1.6 million changes of data | The same results and error texts, to the byte, with one exception below |
| The 31 session tests of the C++ core, with the same fake UIs, against the new one | All pass |
| `dia-core-tests` | 39 of 39 on Windows and on Linux |
| `blood test core` in `runtime/core` | 9 of 9 |
| All web tests | 38 of 38 |
| All engine tests | 35 of 35 |
| The kit's tests | 55 of 55 |

The exception: the old code let paths through that aren't UTF-8, even into the messages to the UI. Now `dia_set` refuses them like any other bad path.

The program that compared old and new is in commit `a2dc82a` (`runtime/core/lab`), together with the old code.

### A mistake that none of these checks found

Under load, the new core lost clicks during swaps. `present()` wrote the package to disk before the host showed the new UI, because everything the core wants done waits for the end of the call. With a slow disk, the old UI stayed on screen and took clicks, while the 100 ms in which its calls still count ran out. The C++ core showed first and wrote then. Fixed in 5e20074, and `session_shows_before_it_writes` checks the order.

`hundred swaps` with the engine, repeated while the engine's tests ran next to it:

| | Runs that lost clicks |
|---|---|
| C++ core | 0 of 27 |
| Blood core with the mistake | 38 of 39, each lost 1 to 9 of about 45 clicks |
| Blood core, fixed | 0 of 12 |

Without the engine's tests next to it, the mistake didn't show in 33 runs, not even with 12 at a time. So the same inputs giving the same results wasn't enough to prove the port: they say nothing about when things happen.

There is another way to lose a click, which both cores have: a call that arrives after the old UI went to sleep is held for ever (`held` in `session.blood`). That one is not fixed here.

### Not explained: a UI that took more than 5 s to say hello

Seen once, in `hundred swaps` with the engine (swap 10), next to all other tests, before the fix. After that not once in 84 runs with the Blood core and 57 with the C++ core, 100 swaps each. In 60 and 33 of them slow swaps were watched for: none took longer than 0.7 s.

- Not a lock and not the graphics of the new UI: until hello, its script only asks for the locale. Everything the graphics need happens on another thread.
- Not the start of a Linux VM, which happened at about the same time: tried once, no effect.
- Still possible: what the engine's thread does before the script's thread starts (DirectWrite in `Fonts::Fonts()`, the CSS), the start of these threads, or the app's own thread. If that is stuck for 5 to 6 s, the UI is blamed for it: `Deadline.is_over` only gives more time if the look at the clock comes more than a fifth too late.
- To catch it: repeat the test next to the others, and let `cdb -pv -p <process> -c "~*k; qd"` print what all threads wait for as soon as a swap takes longer than 0.7 s.

### Before and after

Single parts, the same work in one program, two rounds each on a PC that did other work, too. "Every processor" is what's shipped (`CPU generic`): it costs nothing that could be measured.

| | C++ | Blood, needs AVX2 | Blood, every processor |
|---|---|---|---|
| Read a call of 77 bytes | 1.0 to 1.7 µs | 0.5, 0.3 µs | 0.4, 0.3 µs |
| Read 10,000 tracks (1.7 MB of JSON) | 11.8 to 13.5 ms | 6.3, 7.6 ms | 5.8, 6.1 ms |
| Write them | 3.5 to 5.4 ms | 2.1, 3.0 ms | 2.0, 2.2 ms |
| Check them against the contract | 3.2 to 3.8 ms | 3.0, 1.8 ms | 2.3, 2.6 ms |
| Set them in the store | 14.9 to 18.5 ms | 8.3, 8.7 ms | 9.3, 8.3 ms |
| Collect all of them for a UI | 4.3 to 5.1 ms | **6.7, 6.8 ms** | **7.3, 6.8 ms** |
| Change one of them and collect the change | 2.8 to 4.1 µs | 1.6, 2.7 µs | 2.7, 1.9 µs |

The whole runtime as an app sees it, measured by `dia-app-bench` (`tests/bench/app_bench.cpp`) with the engine as backend. Four rounds, old and new in turn, the last one with the final code:

| | C++ | Blood |
|---|---|---|
| Longest `dia_set` in another thread during 100 pushes of new packages | 17.4, 11.1, 13.9, 0.5 ms | 0.4, 1.8, 0.4, 0.4 ms |
| How many of these 8 to 9 million calls took longer than 1 ms | 24, 25, 38, 0 | 0, 2, 0, 0 |
| A push of a new package, until it's on screen (median) | 70, 67, 70, 67 ms | 67, 68, 66, 66 ms |
| `dia_set` of 10,000 tracks (1.7 MB) | 19, 12, 16, 16 ms | 7.7, 7.8, 9.2, 8.6 ms |
| `dia_set` of one member of a track | 760, 664, 767, 565 ns | 792, 613, 753, 436 ns |
| `dia_splice` of one item | 382, 312, 347, 256 ns | **692, 417, 676, 366 ns** |
| `dia_open` and all data | 8.5, 14.8, 6.4, 4.7 ms | 12.0, 4.9, 4.7, 4.3 ms |
| From `dia_open` to the first UI on screen (median) | 335, 293, 281, 238 ms | 289, 272, 274, 221 ms |
| Idle: memory in RAM | 30.9, 30.9, 31.4, 31.0 MB | 31.0, 31.2, 31.7, 30.1 MB |
| Idle: private memory, most of it not in RAM | 80.8, 79.0, 79.4, 78.4 MB | **84.4, 85.9, 86.4, 84.6 MB** |
| `diastole.dll` | 2,698,240 bytes | 2,506,240 bytes |
| `diastole_core.dll` | | **933,376 bytes** |

What got worse is in bold: about 740 KB more on disk, 4 to 7 MB more private memory, a splice costs 0.1 to 0.3 µs more, and collecting all data takes longer (the Blood version makes a snapshot along the way).

The long waits of the C++ core weren't there in the fourth round, so they depend on what else the PC does. What this shows is that the new core isn't worse, not that the old one was bad.

### Other systems

| System | Today |
|---|---|
| Windows x64 | Works, all tests. The core is built for every x64 processor (`CPU generic`), unlike the engine, which needs AVX2. |
| Linux x64, arm64 | **The runtime builds, its 39 core tests pass.** The core is linked in statically: `libdiastole.so` is one file (2.18 MB) and shows none of the core's functions. The tests with real UIs haven't run with this core. For arm64 only the core's static library was built, from Windows. |
| macOS, Apple silicon | **Nobody has built it.** The build files are ready, the same as for Linux, and Blood supports the system officially. `mac_view.h` and `mac_view.mm` were changed without a Mac. From Windows the core compiles, only the last step fails, because it calls Apple's `libtool`. |
| macOS, Intel | **Not possible today, so this drops Intel Macs.** Blood has no official build that runs there, and `--emit staticlib` refuses the target. With `--emit cdylib --target x86_64-apple-darwin` the compiler does its part, even on Windows, and only the link step fails here. On a Mac with Apple silicon that may give a working `.dylib`, but nobody has tried, and Blood's authors promise nothing for it. |
| Windows on ARM | `--target aarch64-pc-windows-msvc` builds the core's DLL (796 KB). Nobody has run it. |

Two cores aren't worth keeping for Intel Macs: every change of the session would have to be made and tested twice. If they're wanted after all, try the `.dylib` first.

### Next

1. Linux: run `run.mjs` and the kit's tests with this core, as [linux.md](linux.md) describes. Tried so far: `cmake -S <copy of the sources> -B <build> -G Ninja -DCMAKE_BUILD_TYPE=Release -DDIASTOLE_TOOLCHAIN=<folder with blood/>`, then `cmake --build <build> --target diastole dia-core-tests diastole-preview`. It needs a clang in the PATH, besides the C++ compiler. `toolchain/get.mjs` is meant to download Blood there, too, but only its Windows part has run.
2. macOS: `./build.sh` on a Mac with Apple silicon. Not tried: `get.mjs`, the changes in `mac_view`, `-load_hidden` in `runtime/CMakeLists.txt`. It downloads 145 MB, on every run of the GitHub workflow, too, unless that keeps `toolchain/blood`.
3. The calls that are held for ever, and the UI that took 5 s, see above.
4. Not tested: a data folder or packages with letters outside of ASCII in their paths.

### Commands

In Git Bash: `. toolchain/env.sh; cd runtime/core; blood check; blood test core`. Everything else as before: `build.cmd`, `build\bin\dia-core-tests.exe [part of a name]`, `node tests\runtime\run.mjs`. The measurement: `dia-app-bench <folder with diastole.dll> demo\player\contract.json demo\player\app.data.json <player.dia> <two other packages for the player> [web|engine]`; `node tests\runtime\run.mjs --only sizes --keep` leaves some packages behind.

## What else could be Blood

| Part | Lines | Recommendation | Why |
|---|---|---|---|
| `runtime/src/core` | 2,700 | **Blood, done** | Everything a UI or a package says goes through it, it knows nothing about the system, and it had the best tests |
| `runtime/src/core/json`, `package`, `sha256` | 880 | Later, if at all | The core has its own versions already. The rest is for our own files and for the preview program. It could ask the core's DLL instead, but then the kit has to bring that along. |
| `runtime/src/view.cpp`, `api.cpp`, `announcement.cpp`, `web_common.cpp` | 700 | Stay in C++ | Locks, threads, timers and the message loop. This is the glue that the core needs around it in any case. |
| `runtime/src/win` (also `mac`, `linux`) | 1,900 | Stay in C++ | WebView2 is COM with callbacks. In Blood every method takes about 5 lines by hand, all of them unsafe, so nothing would be safer. The Mac needs Objective-C. |
| `engine/host`, `engine/script` | 2,800 | Stay in C++ for now | The binding to QuickJS is 170 calls of C functions, 51 of them only to count references. All of them would be unsafe in Blood, too. What would help: move decisions out of it into `engine/core`, piece by piece, for example the canvas API's state. |
| `engine/win` | 4,200 | Stay in C++ | Direct3D, DirectWrite and window messages: COM again, and HLSL |
| `runtime/preview`, launcher, demo | 1,300 | Stay in C++ | Small, and the demo should show what an app in C++ looks like |

## Experiments (Blood 0.0.27, Windows)

A small Blood DLL and a C++ program that calls it.

| Question | Answer |
|---|---|
| What does a call cost? | 5 ns for an empty one, 25 ns with the state behind a number (`std.hot`), 5 ns more for a callback into C |
| Callback from Blood to C, from another thread | Works, with the function pointer as a number (`@indirect`). The other thread needs no preparation. |
| Calling back in while the state is in use | The inner call is refused (`Busy`), nothing breaks. So the core must not call the host in the middle of its work, if the host may come back in. |
| Eight threads use the same state at once | 84 % of the calls are refused (`Busy`). The C side needs a lock of its own. |
| A trap | The call returns 0, `blood_last_trap_code()` and `blood_last_trap_msg()` say why ("index 99 out of bounds for len 3", with file and line). The app goes on. But the state that was in use is gone for good. 1,000 traps take 1 ms. |
| Endless recursion | Ends the process, like in C++ |
| COM | A method can be called through the object's table by hand (tried with `IStream`): 5 lines for each method, all of it unsafe |
| A C++ exception from a callback, through Blood | Comes through |
| Linking statically into `diastole.dll` | Not offered: `--emit staticlib` only knows arm64 Apple and Linux. So Windows needs another DLL. |
| The smallest DLL | 108 KB |
| What a Blood DLL needs | `VCRUNTIME140.dll`. It doesn't come with Windows, so `toolchain/blood.cmake` links it in instead (152af56). |

## Versions and systems

**Blood 0.0.28** (2026-12-30): `engine/core` passes `blood check` without a change, builds in 6 s to a DLL of the same size (512 bytes more), and passes all 174 tests. For us it brings nothing we need: its news are TLS, scrolling in Blood's own UI package, telemetry. Going to it is safe and can wait.
