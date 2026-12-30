// frames.exe <window handle> <seconds>: how many new pictures the window shows per second, seen from outside, and how evenly.
#include <windows.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <windows.graphics.capture.interop.h>
#include <windows.graphics.directx.direct3d11.interop.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Graphics.Capture.h>
#include <winrt/Windows.Graphics.DirectX.h>
#include <winrt/Windows.Graphics.DirectX.Direct3D11.h>
#include <algorithm>
#include <cstdio>
#include <mutex>
#include <vector>
#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "windowsapp.lib")
using namespace winrt;
using namespace winrt::Windows::Graphics::Capture;

int main(int argc, char** argv) {
  if (argc < 3) return 1;
  SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
  init_apartment(apartment_type::multi_threaded);
  const HWND window = reinterpret_cast<HWND>(static_cast<intptr_t>(_strtoi64(argv[1], nullptr, 0)));
  com_ptr<ID3D11Device> device;
  check_hresult(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0, D3D11_SDK_VERSION, device.put(), nullptr, nullptr));
  com_ptr<::IInspectable> inspectable;
  check_hresult(CreateDirect3D11DeviceFromDXGIDevice(device.as<IDXGIDevice>().get(), inspectable.put()));
  const auto direct3d = inspectable.as<winrt::Windows::Graphics::DirectX::Direct3D11::IDirect3DDevice>();
  GraphicsCaptureItem item{nullptr};
  const auto interop = get_activation_factory<GraphicsCaptureItem, IGraphicsCaptureItemInterop>();
  check_hresult(interop->CreateForWindow(window, guid_of<ABI::Windows::Graphics::Capture::IGraphicsCaptureItem>(), put_abi(item)));
  const auto pool = Direct3D11CaptureFramePool::CreateFreeThreaded(direct3d, winrt::Windows::Graphics::DirectX::DirectXPixelFormat::B8G8R8A8UIntNormalized, 3, item.Size());
  std::mutex lock;
  std::vector<double> times;
  pool.FrameArrived([&](const auto& from, const auto&) {
    while (const auto frame = from.TryGetNextFrame()) {
      const double at = double(frame.SystemRelativeTime().count()) / 1e4;   // ms
      std::lock_guard hold(lock);
      times.push_back(at);
    }
  });
  const auto session = pool.CreateCaptureSession(item);
  try { session.IsBorderRequired(false); } catch (...) {}
  try { session.IsCursorCaptureEnabled(false); } catch (...) {}
  try { session.MinUpdateInterval(std::chrono::milliseconds(1)); } catch (...) {}   // otherwise at most 60 a second
  session.StartCapture();
  Sleep(500);
  { std::lock_guard hold(lock); times.clear(); }
  Sleep(DWORD(atof(argv[2]) * 1000));
  session.Close();
  std::lock_guard hold(lock);
  if (times.size() < 3) { printf("0 0 0 0\n"); return 0; }
  std::vector<double> gaps;
  for (size_t i = 1; i < times.size(); i++) gaps.push_back(times[i] - times[i - 1]);
  std::sort(gaps.begin(), gaps.end());
  const double span = times.back() - times.front();
  // Frames a second, then the gap between two of them in ms: median, 95 %, longest.
  printf("%.1f %.1f %.1f %.1f\n", double(times.size() - 1) * 1000 / span, gaps[gaps.size() / 2], gaps[size_t(double(gaps.size()) * 0.95)], gaps.back());
}
