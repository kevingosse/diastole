#include "frame_watch.h"

#include <windows.h>

#include <d3d11.h>
#include <dxgi.h>
#include <unknwn.h>
#include <windows.graphics.capture.interop.h>
#include <windows.graphics.directx.direct3d11.interop.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Graphics.Capture.h>
#include <winrt/Windows.Graphics.DirectX.Direct3D11.h>

#include <mutex>

namespace wgc = winrt::Windows::Graphics::Capture;
namespace wgd = winrt::Windows::Graphics::DirectX;

struct FrameWatch::State {
  std::mutex mutex;
  bool stopped = false;
  Look look;
  winrt::com_ptr<ID3D11Device> device;
  winrt::com_ptr<ID3D11DeviceContext> context;
  winrt::com_ptr<ID3D11Texture2D> staging;
  wgd::Direct3D11::IDirect3DDevice winrt_device{nullptr};
  wgc::GraphicsCaptureItem item{nullptr};
  wgc::Direct3D11CaptureFramePool pool{nullptr};
  wgc::GraphicsCaptureSession session{nullptr};
  winrt::Windows::Graphics::SizeInt32 size{};
  bool ok = false;
};

double FrameWatch::now_ms() {
  static const double scale = [] {
    LARGE_INTEGER f;
    QueryPerformanceFrequency(&f);
    return 1000.0 / static_cast<double>(f.QuadPart);
  }();
  LARGE_INTEGER c;
  QueryPerformanceCounter(&c);
  return static_cast<double>(c.QuadPart) * scale;
}

FrameWatch::FrameWatch(AppWindow window, Look look) : state_(std::make_shared<State>()) {
  State& s = *state_;
  s.look = std::move(look);
  try {
    D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0, D3D11_SDK_VERSION,
                      s.device.put(), nullptr, s.context.put());
    winrt::com_ptr<IInspectable> inspectable;
    winrt::check_hresult(CreateDirect3D11DeviceFromDXGIDevice(s.device.as<IDXGIDevice>().get(), inspectable.put()));
    s.winrt_device = inspectable.as<wgd::Direct3D11::IDirect3DDevice>();

    const auto interop = winrt::get_activation_factory<wgc::GraphicsCaptureItem, IGraphicsCaptureItemInterop>();
    winrt::check_hresult(interop->CreateForWindow(static_cast<HWND>(window), winrt::guid_of<wgc::GraphicsCaptureItem>(), winrt::put_abi(s.item)));
    s.size = s.item.Size();
    s.pool = wgc::Direct3D11CaptureFramePool::CreateFreeThreaded(s.winrt_device, wgd::DirectXPixelFormat::B8G8R8A8UIntNormalized, 6, s.size);
    s.session = s.pool.CreateCaptureSession(s.item);
    s.session.IsCursorCaptureEnabled(false);
    try { s.session.IsBorderRequired(false); } catch (...) {}
    // Ask for every frame, not at most 60 per second.
    try { s.session.MinUpdateInterval(std::chrono::milliseconds(1)); } catch (...) {}

    s.pool.FrameArrived([weak = std::weak_ptr(state_)](const wgc::Direct3D11CaptureFramePool& pool, const auto&) {
      const auto self = weak.lock();
      if (!self) return;
      std::lock_guard lock(self->mutex);
      if (self->stopped) return;
      while (const auto frame = pool.TryGetNextFrame()) {
        // SystemRelativeTime is the moment of composition, on the performance counter's clock.
        const double ms = static_cast<double>(frame.SystemRelativeTime().count()) / 10000.0;
        winrt::com_ptr<ID3D11Texture2D> texture;
        frame.Surface().as<::Windows::Graphics::DirectX::Direct3D11::IDirect3DDxgiInterfaceAccess>()->GetInterface(IID_PPV_ARGS(texture.put()));
        D3D11_TEXTURE2D_DESC desc;
        texture->GetDesc(&desc);
        if (!self->staging) {
          desc.Usage = D3D11_USAGE_STAGING;
          desc.BindFlags = 0;
          desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
          desc.MiscFlags = 0;
          self->device->CreateTexture2D(&desc, nullptr, self->staging.put());
        }
        for (int look = 1; look <= kLooks; ++look) {
          if (look > 1) Sleep(kPause);
          self->context->CopyResource(self->staging.get(), texture.get());
          D3D11_MAPPED_SUBRESOURCE map;
          if (FAILED(self->context->Map(self->staging.get(), 0, D3D11_MAP_READ, 0, &map))) break;
          const bool fine = self->look(ms, {static_cast<const uint8_t*>(map.pData), map.RowPitch, desc.Width, desc.Height}, look);
          self->context->Unmap(self->staging.get(), 0);
          if (fine) break;
        }
      }
    });
    s.session.StartCapture();
    s.ok = true;
  } catch (const winrt::hresult_error& e) {
    OutputDebugStringW(e.message().c_str());
  }
}

FrameWatch::~FrameWatch() {
  {
    std::lock_guard lock(state_->mutex);
    state_->stopped = true;
  }
  if (state_->session) state_->session.Close();
  if (state_->pool) state_->pool.Close();
}

bool FrameWatch::running() const { return state_->ok; }
void FrameWatch::catch_up() {}  // they come at once
