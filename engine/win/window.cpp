#include "window.h"
#include <algorithm>

namespace dia {
namespace {

constexpr UINT CHAIN_FLAGS = DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT;

}  // namespace

std::unique_ptr<Window> Window::create(const Device& device, uint32_t width, uint32_t height, bool transparent) {
    std::unique_ptr<Window> window(new Window(device));
    window->transparent_ = transparent;
    window->width_ = window->buffer_width_ = width;
    window->height_ = window->buffer_height_ = height;

    ComPtr<IDXGIDevice> dxgi_device;
    ComPtr<IDXGIAdapter> adapter;
    ComPtr<IDXGIFactory2> factory;
    if (FAILED(device.device.As(&dxgi_device)) || FAILED(dxgi_device->GetAdapter(&adapter))
        || FAILED(adapter->GetParent(IID_PPV_ARGS(&factory))))
        return nullptr;

    DXGI_SWAP_CHAIN_DESC1 desc{};
    desc.Width = width;
    desc.Height = height;
    desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    desc.BufferCount = BUFFERS;
    desc.Scaling = DXGI_SCALING_STRETCH;                // the only one allowed here
    desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL; // keeps what was drawn, for partial redraws
    desc.AlphaMode = transparent ? DXGI_ALPHA_MODE_PREMULTIPLIED : DXGI_ALPHA_MODE_IGNORE;
    desc.Flags = CHAIN_FLAGS;
    ComPtr<IDXGISwapChain1> chain;
    if (FAILED(factory->CreateSwapChainForComposition(device.device.Get(), &desc, nullptr, &chain))
        || FAILED(chain.As(&window->chain_)))
        return nullptr;
    window->chain_->SetMaximumFrameLatency(1);
    window->ready_ = window->chain_->GetFrameLatencyWaitableObject();
    WaitForSingleObject(window->ready_, 0);             // it starts with one, for a frame that never was
    return window->open_buffer() ? std::move(window) : nullptr;
}

bool Window::attach(HWND hwnd) {
    if (target_)
        return true;
    return SUCCEEDED(DCompositionCreateDevice2(nullptr, IID_PPV_ARGS(&composition_)))
        && SUCCEEDED(composition_->CreateTargetForHwnd(hwnd, TRUE, &target_))
        && SUCCEEDED(composition_->CreateVisual(&visual_)) && SUCCEEDED(visual_->SetContent(chain_.Get()))
        && SUCCEEDED(target_->SetRoot(visual_.Get())) && SUCCEEDED(composition_->Commit());
}

Window::~Window() {
    if (ready_)
        CloseHandle(ready_);
}

bool Window::wait(HANDLE other, DWORD milliseconds) {
    const HANDLE handles[] = { ready_, other };
    if (on_the_way_ && WaitForMultipleObjects(other ? 2 : 1, handles, FALSE, milliseconds) == WAIT_OBJECT_0)
        on_the_way_ = false;
    return !on_the_way_;
}

bool Window::open_buffer() {
    std::ranges::fill(changes_, area());
    presented_ = false;
    return SUCCEEDED(chain_->GetBuffer(0, IID_PPV_ARGS(&texture_)))
        && SUCCEEDED(device_.device->CreateRenderTargetView(texture_.Get(), nullptr, &view_));
}

bool Window::resize_buffers(uint32_t width, uint32_t height, bool& bindings_lost) {
    // Nothing may refer to the old buffers any more, not even commands on their way to the GPU.
    texture_ = nullptr;
    view_ = nullptr;
    device_.context->ClearState();
    device_.context->Flush();
    bindings_lost = true;
    buffer_width_ = width;
    buffer_height_ = height;
    return SUCCEEDED(chain_->ResizeBuffers(0, width, height, DXGI_FORMAT_UNKNOWN, CHAIN_FLAGS)) && open_buffer();
}

bool Window::resize(uint32_t width, uint32_t height, bool& bindings_lost) {
    constexpr uint32_t ROOM = 256;          // so that dragging an edge doesn't make new buffers for every pixel
    constexpr uint32_t SETTLED = 60;        // frames
    if (width == width_ && height == height_) {
        const bool exact = buffer_width_ == width && buffer_height_ == height;
        return exact || ++frames_since_resize_ < SETTLED || resize_buffers(width, height, bindings_lost);
    }
    width_ = width;
    height_ = height;
    frames_since_resize_ = 0;
    std::ranges::fill(changes_, area());
    // Not SetSourceSize: DirectComposition would stretch the picture to the size of the buffers.
    const auto fits = [](uint32_t needed, uint32_t current) { return needed <= current && current <= needed + 2 * ROOM; };
    const auto with_room = [](uint32_t needed) {
        return std::min<uint32_t>((needed / ROOM + 1) * ROOM, D3D11_REQ_TEXTURE2D_U_OR_V_DIMENSION);
    };
    return (fits(width, buffer_width_) && fits(height, buffer_height_))
        || resize_buffers(with_room(width), with_room(height), bindings_lost);
}

Area Window::stale(Area changed) const {
    for (const Area& change : changes_)
        changed = unite(changed, change);
    return changed;
}

HRESULT Window::present(Area changed) {
    changed = intersect(changed, area());
    // Whoever draws waits until the screen has taken the frame, so every frame is presented, if with a single pixel.
    if (changed.empty())
        changed = { 0, 0, 1, 1 };
    RECT rect{ changed.left, changed.top, changed.right, changed.bottom };
    DXGI_PRESENT_PARAMETERS parameters{};
    if (presented_ && changed != area()) {
        parameters.DirtyRectsCount = 1;
        parameters.pDirtyRects = &rect;
    }
    const HRESULT result = chain_->Present1(1, 0, &parameters);
    std::shift_right(std::begin(changes_), std::end(changes_), 1);
    changes_[0] = presented_ && SUCCEEDED(result) ? changed : area();
    on_the_way_ = presented_ = SUCCEEDED(result);
    presented_at_ = GetTickCount64();
    return result;
}

ComPtr<ID3D11Texture2D> Window::presented() const {
    ComPtr<ID3D11Texture2D> texture;
    chain_->GetBuffer(presented_ ? BUFFERS - 1 : 0, IID_PPV_ARGS(&texture));
    return texture;
}

}  // namespace dia
