#include "device.h"
#ifdef _DEBUG
#include <cstdio>
#endif

namespace dia {
namespace {

ComPtr<IDXGIFactory1> make_factory() {
    ComPtr<IDXGIFactory1> factory;
    CreateDXGIFactory1(IID_PPV_ARGS(&factory));
    return factory;
}

std::string to_utf8(const wchar_t* text) {
    char buffer[256] = {};
    WideCharToMultiByte(CP_UTF8, 0, text, -1, buffer, sizeof buffer - 1, nullptr, nullptr);
    return buffer;
}

std::unique_ptr<Device> try_create(IDXGIAdapter1* adapter, D3D_DRIVER_TYPE type) {
    // The driver's helper threads cost memory and wake up the CPU, and this renderer has nothing for them to do. Not
    // SINGLETHREADED: images can come from another thread than the one that draws.
    UINT flags = D3D11_CREATE_DEVICE_PREVENT_INTERNAL_THREADING_OPTIMIZATIONS;
#ifdef _DEBUG
    flags |= D3D11_CREATE_DEVICE_DEBUG;
#endif
    const D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_0;
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    auto create = [&] {
        return D3D11CreateDevice(adapter, type, nullptr, flags, &level, 1, D3D11_SDK_VERSION, &device, nullptr, &context);
    };
    HRESULT result = create();
    if (result == DXGI_ERROR_SDK_COMPONENT_MISSING) {   // the debug layer isn't installed on every PC
        flags &= ~D3D11_CREATE_DEVICE_DEBUG;
        result = create();
    }
    auto made = std::make_unique<Device>();
    if (FAILED(result) || FAILED(device.As(&made->device)) || FAILED(context.As(&made->context)))
        return nullptr;

    ComPtr<IDXGIDevice> dxgi_device;
    ComPtr<IDXGIAdapter> used;
    DXGI_ADAPTER_DESC desc{};
    if (SUCCEEDED(device.As(&dxgi_device)) && SUCCEEDED(dxgi_device->GetAdapter(&used)))
        used->GetDesc(&desc);
    made->adapter = desc.AdapterLuid;
    made->name = to_utf8(desc.Description);
    made->software = type == D3D_DRIVER_TYPE_WARP;
    return made;
}

}  // namespace

std::unique_ptr<Device> Device::create(IDXGIAdapter1* adapter) {
    std::unique_ptr<Device> device;
    if (adapter)
        device = try_create(adapter, D3D_DRIVER_TYPE_UNKNOWN);
    if (!device)
        device = try_create(nullptr, D3D_DRIVER_TYPE_HARDWARE);
    if (!device)
        device = try_create(nullptr, D3D_DRIVER_TYPE_WARP);
    return device;
}

void Device::print_complaints() const {
#ifdef _DEBUG
    ComPtr<ID3D11InfoQueue> queue;
    if (FAILED(device.As(&queue)))
        return;
    for (UINT64 i = 0; i < queue->GetNumStoredMessages(); i++) {
        SIZE_T size = 0;
        queue->GetMessage(i, nullptr, &size);
        const auto memory = std::make_unique<std::byte[]>(size);
        auto* message = reinterpret_cast<D3D11_MESSAGE*>(memory.get());
        if (SUCCEEDED(queue->GetMessage(i, message, &size)) && message->Severity <= D3D11_MESSAGE_SEVERITY_WARNING)
            std::fprintf(stderr, "Direct3D: %s\n", message->pDescription);
    }
    queue->ClearStoredMessages();
#endif
}

ComPtr<IDXGIAdapter1> adapter_of_monitor(HMONITOR monitor) {
    ComPtr<IDXGIFactory1> factory = make_factory();
    ComPtr<IDXGIAdapter1> adapter;
    for (UINT i = 0; factory && SUCCEEDED(factory->EnumAdapters1(i, &adapter)); i++) {
        ComPtr<IDXGIOutput> output;
        for (UINT j = 0; SUCCEEDED(adapter->EnumOutputs(j, &output)); j++) {
            DXGI_OUTPUT_DESC desc;
            if (SUCCEEDED(output->GetDesc(&desc)) && desc.Monitor == monitor)
                return adapter;
        }
    }
    return nullptr;
}

ComPtr<IDXGIAdapter1> adapter_by_number(uint32_t number) {
    ComPtr<IDXGIFactory1> factory = make_factory();
    ComPtr<IDXGIAdapter1> adapter;
    if (factory)
        factory->EnumAdapters1(number, &adapter);
    return adapter;
}

}  // namespace dia
