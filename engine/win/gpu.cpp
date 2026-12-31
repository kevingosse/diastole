#include "gpu.h"
#include "area.h"
#include "atlas.h"
#include "images.h"
#include "renderer.h"
#include "text.h"
#include "timer.h"
#include "window.h"
#include <atomic>
#include <cstring>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>
#include <utility>
#include <vector>

using namespace dia;

namespace {

// A texture instead of a window.
struct OffScreen {
    ComPtr<ID3D11Texture2D> texture;
    ComPtr<ID3D11RenderTargetView> view;
    uint32_t width = 0, height = 0;

    bool resize(const Device& device, uint32_t new_width, uint32_t new_height, bool& is_new) {
        if (texture && width == new_width && height == new_height)
            return true;
        is_new = true;
        width = new_width;
        height = new_height;
        const D3D11_TEXTURE2D_DESC desc{ width, height, 1, 1, DXGI_FORMAT_B8G8R8A8_UNORM, { 1, 0 }, D3D11_USAGE_DEFAULT,
                                         D3D11_BIND_RENDER_TARGET, 0, 0 };
        return SUCCEEDED(device.device->CreateTexture2D(&desc, nullptr, texture.ReleaseAndGetAddressOf()))
            && SUCCEEDED(device.device->CreateRenderTargetView(texture.Get(), nullptr, view.ReleaseAndGetAddressOf()));
    }
};

// What belongs to one Direct3D device, and has to be made again when it's lost. All UIs on the same graphics adapter share
// it: a device costs several MB, dozens of threads in the driver and 20 ms, and drivers don't give back everything.
struct Graphics {
    const std::unique_ptr<Device> device;
    Renderer renderer;
    const LUID wanted_adapter;          // the device may be on another one, if this one didn't work
    std::atomic<bool> broken = false;   // no new UI may begin with it
    int awake = 0;                      // how many UIs draw at the moment. Only for whoever has the turn

    Graphics(std::unique_ptr<Device> made, const LUID& wanted) : device(std::move(made)), renderer(*device), wanted_adapter(wanted) {}
};

bool same(const LUID& a, const LUID& b) { return a.LowPart == b.LowPart && a.HighPart == b.HighPart; }

// Null without a working device.
std::shared_ptr<Graphics> get_graphics(IDXGIAdapter1* adapter) {
    static std::mutex mutex;            // whoever comes second gets what the first one is making
    static auto& known = *new std::vector<std::weak_ptr<Graphics>>;     // never destroyed: threads may outlive main()
    DXGI_ADAPTER_DESC1 desc{};
    if (adapter)
        adapter->GetDesc1(&desc);
    const std::lock_guard lock(mutex);
    std::erase_if(known, [](const auto& graphics) { return graphics.expired(); });
    for (const auto& one : known) {
        std::shared_ptr<Graphics> graphics = one.lock();
        if (graphics && !graphics->broken && !graphics->device->lost() && same(graphics->wanted_adapter, desc.AdapterLuid))
            return graphics;
    }
    std::unique_ptr<Device> device = Device::create(adapter);
    if (!device)
        return nullptr;
    auto graphics = std::make_shared<Graphics>(std::move(device), desc.AdapterLuid);
    if (!graphics->renderer.ready())
        return nullptr;
    known.push_back(graphics);
    return graphics;
}

}  // namespace

struct dia_gpu {
    HWND hwnd = nullptr;
    uint32_t width = 0, height = 0;
    std::optional<uint32_t> fixed_adapter;
    HMONITOR monitor = nullptr;         // that the device was chosen for

    Atlas atlas;
    Images images;
    Text text{ atlas };
    std::shared_ptr<Graphics> graphics; // null while there is no working device
    // These belong to its device.
    std::unique_ptr<Window> window;
    OffScreen off_screen;
    GpuTimer timer;
    bool awake = false;                 // counted in graphics

    std::thread starting;               // opens the graphics, while the program prepares its first frame
    dia_platform platform{};
    bool measuring = false, lose_device = false;

    HMONITOR current_monitor() const {
        // Off screen: the main monitor's adapter is the one that is awake anyway.
        return hwnd ? MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST) : MonitorFromPoint({ 0, 0 }, MONITOR_DEFAULTTOPRIMARY);
    }

    // Without a size of its own, because that can change meanwhile. Drivers take long to load, so this can run on any thread.
    void open(uint32_t first_width, uint32_t first_height) {
        const ComPtr<IDXGIAdapter1> adapter = fixed_adapter ? adapter_by_number(*fixed_adapter) : adapter_of_monitor(monitor);
        graphics = get_graphics(adapter.Get());
        if (!graphics || !hwnd)
            return;
        // Most are opaque. This one is replaced if the first frame isn't.
        const auto turn = graphics->device->turn();
        window = Window::create(*graphics->device, first_width, first_height, false);
    }

    void start() {
        monitor = current_monitor();
        starting = std::thread([this, w = width, h = height] { open(w, h); });
    }

    // Everything that needs the graphics calls this first.
    void finish_start() {
        if (starting.joinable()) {
            starting.join();
            connect();
        }
    }

    void connect() {
        const Device* device = graphics ? graphics->device.get() : nullptr;
        atlas.use(device);
        images.use(device);
    }

    // Has to have the turn.
    void set_awake(bool on) {
        if (on != awake)
            graphics->awake += on ? 1 : -1;
        awake = on;
        if (graphics->awake == 0)
            graphics->renderer.trim();
    }

    void stop() {
        finish_start();
        if (!graphics)
            return;
        {
            const auto turn = graphics->device->turn();
            set_awake(false);
            graphics->renderer.unbind();
            atlas.use(nullptr);
            images.use(nullptr);
            window = nullptr;
            off_screen = {};
            timer = {};
            graphics->device->context->Flush();
        }
        graphics = nullptr;
    }

    bool restart() {
        stop();
        monitor = current_monitor();
        open(width, height);
        connect();
        return graphics != nullptr;
    }

    // Drawing on an adapter that doesn't drive the monitor costs a copy between them for every frame.
    bool on_other_adapter() {
        if (!hwnd || fixed_adapter)
            return false;
        const HMONITOR now = current_monitor();
        if (now == monitor)
            return false;
        monitor = now;
        const ComPtr<IDXGIAdapter1> adapter = adapter_of_monitor(now);
        DXGI_ADAPTER_DESC1 desc;
        return adapter && SUCCEEDED(adapter->GetDesc1(&desc))
            && !same(desc.AdapterLuid, graphics->device->adapter);
    }

    bool open_window(bool transparent);
    bool draw(const dia_frame& frame);
};

// Makes the swap chain fit the window. False if it can't be used.
bool dia_gpu::open_window(bool transparent) {
    if (!window || window->transparent() != transparent) {
        window = nullptr;
        graphics->renderer.unbind();
        graphics->device->context->Flush();
        window = Window::create(*graphics->device, width, height, transparent);
    }
    bool bindings_lost = false;
    const bool usable = window && window->attach(hwnd) && window->resize(width, height, bindings_lost);
    if (bindings_lost)
        graphics->renderer.forget_bindings();
    return usable;
}

// False if something went wrong, which almost always means that the device is lost.
bool dia_gpu::draw(const dia_frame& frame) {
    const Device& device = *graphics->device;
    Renderer& renderer = graphics->renderer;
    const auto turn = device.turn();
    set_awake(true);
    bool new_texture = false;
    if (hwnd ? !open_window(frame.clear[3] < 1) : !off_screen.resize(device, width, height, new_texture))
        return false;
    ID3D11Texture2D* const texture = hwnd ? window->texture() : off_screen.texture.Get();
    ID3D11RenderTargetView* const view = hwnd ? window->view() : off_screen.view.Get();
    const Area all = hwnd ? window->area() : Area{ 0, 0, int32_t(width), int32_t(height) };
    const bool everything = frame.damage[2] == 0 || new_texture;
    const Area changed = everything ? all : intersect(all, renderer.repaint_area(frame, cover(frame.damage)));
    const Area stale = hwnd ? intersect(all, renderer.repaint_area(frame, window->stale(changed))) : changed;

    if (measuring)
        timer.begin(device);
    const bool drawn = stale.empty() || renderer.draw(frame, texture, view, stale, atlas, images);
    if (measuring)
        timer.end(device);
    if (!drawn)
        return false;
    if (hwnd)
        return SUCCEEDED(window->present(changed));         // never waits for the screen, so nobody else does either
    device.context->Flush();
    return !device.lost();
}

// ---------------------------------------------------------------------------------------------- interface

namespace {

dia_gpu& self(void* pointer) { return *static_cast<dia_gpu*>(pointer); }

dia_platform make_platform(dia_gpu* gpu) {
    dia_platform p{};
    p.self = gpu;
    p.font = [](void* gpu, const uint8_t* families, size_t length, float weight, float stretch, uint32_t italic) {
        return self(gpu).text.font({ reinterpret_cast<const char*>(families), length }, weight, stretch, italic != 0);
    };
    p.font_metrics = [](void* gpu, uint32_t font, dia_font_metrics* out) { *out = self(gpu).text.metrics(font); };
    p.shape = [](void* gpu, uint32_t font, float size, uint32_t features, const uint8_t* text, size_t length, dia_glyph* out,
                 size_t capacity) {
        return self(gpu).text.shape(font, size, features, { reinterpret_cast<const char*>(text), length }, out, capacity);
    };
    p.glyph_slot = [](void* gpu, uint32_t font, uint32_t glyph, float size, uint32_t quarter, dia_slot* out) {
        self(gpu).finish_start();
        *out = self(gpu).text.slot(font, glyph, size, quarter);
    };
    p.glyph_outline = [](void* gpu, uint32_t font, uint32_t glyph, uint8_t* verbs, size_t verb_capacity, float* values,
                         size_t value_capacity, size_t* value_count) {
        return self(gpu).text.outline(font, glyph, verbs, verb_capacity, values, value_capacity, value_count);
    };
    p.mask_slot = [](void* gpu, uint32_t w, uint32_t h, const uint8_t* coverage, size_t length, dia_slot* out, uint32_t keep) {
        self(gpu).finish_start();
        *out = length >= size_t(w) * h ? self(gpu).atlas.add(Atlas::COVERAGE, w, h, coverage, keep != 0) : dia_slot{};
    };
    p.line_slot = [](void* gpu, uint32_t w, uint32_t h, const dia_piece* pieces, size_t count, dia_slot* out, uint32_t keep) {
        self(gpu).finish_start();
        *out = self(gpu).atlas.add_line(w, h, { pieces, count }, keep != 0);
    };
    p.atlas_generation = [](void* gpu) { return self(gpu).atlas.generation(); };
    p.image = [](void* gpu, const uint8_t* bytes, size_t length, uint32_t* width, uint32_t* height) {
        return self(gpu).images.add(bytes, length, width, height);
    };
    p.image_free = [](void* gpu, uint32_t texture) { self(gpu).images.remove(texture); };
    p.begin_frame = [](void* gpu) {
        self(gpu).finish_start();
        self(gpu).atlas.begin_frame();
    };
    return p;
}

dia_gpu* create(std::optional<uint32_t> adapter, void* hwnd, uint32_t width, uint32_t height) {
    auto gpu = std::make_unique<dia_gpu>();
    gpu->fixed_adapter = adapter;
    gpu->hwnd = static_cast<HWND>(hwnd);
    gpu->platform = make_platform(gpu.get());
    dia_gpu_resize(gpu.get(), width, height);
    gpu->start();
    return gpu.release();
}

}  // namespace

dia_gpu* dia_gpu_create(void* hwnd, uint32_t width, uint32_t height) { return create(std::nullopt, hwnd, width, height); }

dia_gpu* dia_gpu_create_on_adapter(uint32_t adapter, void* hwnd, uint32_t width, uint32_t height) {
    return create(adapter, hwnd, width, height);
}

void dia_gpu_destroy(dia_gpu* gpu) {
    if (gpu)
        gpu->stop();
    delete gpu;
}

void dia_gpu_resize(dia_gpu* gpu, uint32_t width, uint32_t height) {
    constexpr uint32_t LARGEST = D3D11_REQ_TEXTURE2D_U_OR_V_DIMENSION;
    gpu->width = std::clamp(width, 1u, LARGEST);
    gpu->height = std::clamp(height, 1u, LARGEST);
}

const dia_platform* dia_gpu_platform(dia_gpu* gpu) { return &gpu->platform; }

int dia_gpu_render(dia_gpu* gpu, const dia_frame* frame) {
    gpu->finish_start();
    const bool lose = std::exchange(gpu->lose_device, false);
    if (gpu->graphics && !gpu->on_other_adapter()) {
        const bool drawn = !lose && gpu->draw(*frame);
        gpu->atlas.end_frame();
        gpu->graphics->device->print_complaints();
        if (drawn)
            return DIA_GPU_DRAWN;
        // The other UIs will notice as well, if it's really lost.
        gpu->graphics->broken = true;
    }
    return gpu->restart() ? DIA_GPU_RESET : DIA_GPU_FAILED;
}

void* dia_gpu_frame_event(dia_gpu* gpu) {
    if (gpu->starting.joinable() || !gpu->window)
        return nullptr;
    return gpu->window->ready_event();
}

void dia_gpu_trim(dia_gpu* gpu) {
    if (gpu->starting.joinable() || !gpu->graphics)
        return;
    const Device& device = *gpu->graphics->device;
    const auto turn = device.turn();
    gpu->set_awake(false);
    if (gpu->graphics->awake)
        return;                 // others still need what they share
    device.context->Flush();
    ComPtr<IDXGIDevice3> dxgi_device;
    if (SUCCEEDED(device.device.As(&dxgi_device)))
        dxgi_device->Trim();
}

int dia_gpu_read_pixels(dia_gpu* gpu, uint8_t* rgba) {
    gpu->finish_start();
    if (!gpu->graphics)
        return 0;
    const Device& device = *gpu->graphics->device;
    auto turn = device.turn();
    const ComPtr<ID3D11Texture2D> source = gpu->hwnd ? (gpu->window ? gpu->window->presented() : nullptr) : gpu->off_screen.texture;
    if (!source)
        return 0;
    D3D11_TEXTURE2D_DESC desc;
    source->GetDesc(&desc);
    if (desc.Width < gpu->width || desc.Height < gpu->height)
        return 0;
    desc.Usage = D3D11_USAGE_STAGING;
    desc.BindFlags = 0;
    desc.MiscFlags = 0;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> copy;
    D3D11_MAPPED_SUBRESOURCE mapped;
    if (FAILED(device.device->CreateTexture2D(&desc, nullptr, &copy)))
        return 0;
    device.context->CopyResource(copy.Get(), source.Get());
    if (FAILED(device.context->Map(copy.Get(), 0, D3D11_MAP_READ, 0, &mapped)))
        return 0;
    turn.unlock();
    for (uint32_t y = 0; y < gpu->height; y++) {
        const uint8_t* from = static_cast<const uint8_t*>(mapped.pData) + size_t(y) * mapped.RowPitch;
        for (uint32_t x = 0; x < gpu->width; x++, from += 4, rgba += 4) {
            rgba[0] = from[2];
            rgba[1] = from[1];
            rgba[2] = from[0];
            rgba[3] = from[3];
        }
    }
    turn.lock();
    device.context->Unmap(copy.Get(), 0);
    return 1;
}

void dia_gpu_get_info(dia_gpu* gpu, dia_gpu_info* info) {
    gpu->finish_start();
    *info = {};
    info->atlas_bytes = gpu->atlas.bytes();
    info->image_bytes = gpu->images.bytes();
    if (!gpu->graphics)
        return;
    const auto turn = gpu->graphics->device->turn();
    strncpy_s(info->adapter, gpu->graphics->device->name.c_str(), _TRUNCATE);
    info->software = gpu->graphics->device->software;
    info->draw_calls = gpu->graphics->renderer.draw_calls();
    info->layer_bytes = gpu->graphics->renderer.layer_bytes();
    info->gpu_ms = gpu->timer.milliseconds();
}

void dia_gpu_measure(dia_gpu* gpu, int on) { gpu->measuring = on != 0; }

void dia_gpu_lose_device(dia_gpu* gpu) { gpu->lose_device = true; }
