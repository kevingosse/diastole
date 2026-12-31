// Measures a finished diastole.dll the way an app sees it, to compare two builds:
//
//   dia-app-bench <folder with diastole.dll> <contract.json> <data.json> <built-in ui> <two other uis> [web|engine]
//
// The window is out of sight and takes no focus.
#include <windows.h>
#include <psapi.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <string>
#include <thread>
#include <vector>

#include "../../runtime/include/diastole.h"

static std::string read(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), {}};
}
static double now() { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
static double since_start_of_process() {
  FILETIME created, x, y, z, current;
  GetProcessTimes(GetCurrentProcess(), &created, &x, &y, &z);
  GetSystemTimePreciseAsFileTime(&current);
  const auto n = [](FILETIME f) { return static_cast<double>(ULARGE_INTEGER{{f.dwLowDateTime, f.dwHighDateTime}}.QuadPart); };
  return (n(current) - n(created)) / 10000;
}
static double median(std::vector<double> v) { std::sort(v.begin(), v.end()); return v.empty() ? 0 : v[v.size() / 2]; }
static double worst(const std::vector<double>& v) { return v.empty() ? 0 : *std::max_element(v.begin(), v.end()); }

static int g_swapped = 0;
static void on_event(void*, dia_view*, const dia_event* e) {
  if (e->type == DIA_EVENT_SWAPPED) ++g_swapped;
  if (e->type == DIA_EVENT_REJECTED || e->type == DIA_EVENT_ROLLED_BACK) std::printf("event %u %s %s\n", e->type, e->name, e->json);
}
static bool run_until(const std::function<bool()>& done, double ms) {
  for (const double end = now() + ms; now() < end;) {
    MSG m;
    while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&m);
    if (done()) return true;
    MsgWaitForMultipleObjects(0, nullptr, FALSE, 5, QS_ALLINPUT);
  }
  return false;
}
static void run(double ms) { run_until([] { return false; }, ms); }

int wmain(int argc, wchar_t** argv) {
  if (argc < 7) return 2;
  const std::filesystem::path bin = argv[1];
  const HMODULE dll = LoadLibraryExW((bin / "diastole.dll").c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
  if (!dll) return std::printf("can't load diastole.dll: %lu\n", GetLastError()), 1;
#define GET(name) const auto name = reinterpret_cast<decltype(&::name)>(GetProcAddress(dll, #name))
  GET(dia_open); GET(dia_close); GET(dia_last_error); GET(dia_set_bounds); GET(dia_set); GET(dia_splice); GET(dia_load);
  const std::string contract = read(argv[2]), data = read(argv[3]), ui = std::filesystem::path(argv[4]).string();
  const std::string others[2] = {std::filesystem::path(argv[5]).string(), std::filesystem::path(argv[6]).string()};
  const bool web = argc > 7 && std::wstring(argv[7]) == L"web";

  WNDCLASSW c{};
  c.lpfnWndProc = DefWindowProcW;
  c.hInstance = GetModuleHandleW(nullptr);
  c.lpszClassName = L"DiastoleLab";
  RegisterClassW(&c);
  const HWND window = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, c.lpszClassName, L"Diastole lab", WS_POPUP | WS_CLIPCHILDREN,
                                      GetSystemMetrics(SM_XVIRTUALSCREEN) - 3000, 0, 1000, 700, nullptr, nullptr, c.hInstance, nullptr);
  ShowWindow(window, SW_SHOWNOACTIVATE);
  const auto folder = std::filesystem::temp_directory_path() / ("diastole-lab-" + std::to_string(GetCurrentProcessId()));

  dia_config config{sizeof(dia_config)};
  config.app_id = "diastole.lab";
  config.contract = contract.c_str();
  config.builtin_ui = ui.c_str();
  const std::string data_dir = folder.string();
  config.data_dir = data_dir.c_str();
  config.parent = window;
  config.backend = web ? DIA_BACKEND_WEB : DIA_BACKEND_ENGINE;
  config.on_event = on_event;

  dia_view* view = nullptr;
  const auto open = [&] {
    g_swapped = 0;
    view = dia_open(&config);
    if (!view) std::printf("dia_open: %s\n", dia_last_error());
    dia_set_bounds(view, 0, 0, 1000, 700);
    // Its members, one by one: the data file is written by hand, so this splits it at the places where that's easy.
    for (size_t at = data.find("\n  \""); at != std::string::npos;) {
      const size_t end = data.find("\n  \"", at + 1), name = at + 4, close = data.find('"', name), value = data.find(':', close) + 1;
      std::string text = data.substr(value, (end == std::string::npos ? data.rfind('}') : end) - value);
      if (const size_t comma = text.find_last_not_of(" \r\n"); text[comma] == ',') text.resize(comma);
      if (!dia_set(view, data.substr(name, close - name).c_str(), text.c_str())) std::printf("dia_set: %s\n", dia_last_error());
      at = end;
    }
  };
  std::vector<double> opened, on_screen;
  open();
  run_until([] { return g_swapped > 0; }, 20000);
  std::printf("first UI on screen, from the start of the process: %.1f ms\n", since_start_of_process());
  for (int i = 0; i < 12; ++i) {
    run(200);
    dia_close(view);
    run(100);
    const double start = now();
    open();
    opened.push_back(now() - start);
    if (!run_until([] { return g_swapped > 0; }, 20000)) std::printf("no UI\n");
    on_screen.push_back(now() - start);
  }
  std::printf("opening a view: dia_open and all data %.2f ms, first UI on screen after %.1f ms (slowest %.1f)\n", median(opened), median(on_screen), worst(on_screen));

  // Idle
  run(4000);
  PROCESS_MEMORY_COUNTERS_EX2 memory{};
  memory.cb = sizeof memory;
  GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&memory), sizeof memory);
  std::printf("idle: %.1f MB private, %.1f MB of it in RAM\n", memory.PrivateUsage / 1048576.0, memory.PrivateWorkingSetSize / 1048576.0);

  // How long another thread waits while UIs are swapped. Every package is a new one, so its file has to be written, too.
  constexpr int kSwaps = 100;
  std::vector<std::string> variants;
  std::filesystem::create_directories(folder / "variants");
  for (int i = 0; i < kSwaps; ++i) {
    std::string bytes = read(others[i % 2]);
    const size_t created = bytes.find("\"created\":\"20") + 11;
    for (int digit = 2, n = i; digit < 4; ++digit, n /= 10) bytes[created + digit] = static_cast<char>('0' + n % 10);
    const auto file = folder / "variants" / (std::to_string(i) + ".dia");
    std::ofstream(file, std::ios::binary) << bytes;
    variants.push_back(file.string());
  }
  std::atomic<bool> stop{false};
  double longest = 0;
  int calls_made = 0, slow = 0;
  std::thread other([&] {
    for (; !stop; ++calls_made) {
      const std::string value = std::to_string(calls_made % 1000 / 1000.0);
      const double start = now();
      dia_set(view, "volume", value.c_str());
      const double ms = now() - start;
      longest = std::max(longest, ms);
      if (ms > 1) ++slow;
    }
  });
  g_swapped = 0;
  std::vector<double> swaps;
  for (int i = 0; i < kSwaps; ++i) {
    const double start = now();
    dia_load(view, variants[i].c_str());
    run_until([&] { return g_swapped > i; }, 20000);
    swaps.push_back(now() - start);
  }
  stop = true;
  other.join();
  std::printf("%d swaps to new packages: median %.1f ms, slowest %.1f. Meanwhile %d calls of dia_set from another thread: %d took longer than 1 ms, the longest %.2f ms\n",
              g_swapped, median(swaps), worst(swaps), calls_made, slow, longest);

  // Many tracks
  std::string tracks[2];
  for (int k = 0; k < 2; ++k) {
    tracks[k] = "[";
    for (int i = 0; i < 10000; ++i)
      tracks[k] += (i ? "," : "") + std::string("{\"id\":\"t") + std::to_string(i) + "\",\"title\":\"Song number " + std::to_string(i + k) +
                   "\",\"artist\":\"Somebody Else\",\"album\":\"The Album\",\"year\":2024,\"genre\":\"Ambient\",\"durationSec\":254,\"hue\":198,\"liked\":true,\"plays\":12}";
    tracks[k] += "]";
  }
  run(300);
  std::vector<double> whole, member, splice;
  for (int i = 0; i < 10; ++i) {
    const double start = now();
    if (!dia_set(view, "tracks", tracks[i % 2].c_str())) std::printf("dia_set: %s\n", dia_last_error());
    whole.push_back(now() - start);
  }
  run(1500);
  for (int round = 0; round < 20; ++round) {
    double start = now();
    for (int i = 0; i < 2000; ++i) dia_set(view, ("tracks[" + std::to_string(i * 5) + "].liked").c_str(), round % 2 ? "true" : "false");
    member.push_back((now() - start) / 2000 * 1e6);
    start = now();
    for (int i = 0; i < 100; ++i) {
      dia_splice(view, "queue", 0, 0, "[\"t1\"]");
      dia_splice(view, "queue", 0, 1, "[]");
    }
    splice.push_back((now() - start) / 200 * 1e6);
  }
  run(500);
  std::atomic<int> calls{0};
  std::vector<std::thread> threads;
  const double start = now();
  for (int t = 0; t < 4; ++t)
    threads.emplace_back([&, t] {
      for (int i = 0; i < 50000; ++i) {
        dia_set(view, ("tracks[" + std::to_string((i * 4 + t) % 10000) + "].plays").c_str(), std::to_string(i).c_str());
        ++calls;
      }
    });
  for (auto& t : threads) t.join();
  const double all = now() - start;
  std::printf("dia_set of 10,000 tracks (%.1f MB): %.1f ms; of one member in there: %.0f ns; splice: %.0f ns; from 4 threads at once: %.0f calls per ms\n",
              tracks[0].size() / 1e6, median(whole), median(member), median(splice), calls / all);
  dia_close(view);
  run(100);
  std::error_code ec;
  std::filesystem::remove_all(folder, ec);
  return 0;
}
