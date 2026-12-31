#pragma once
#include <d3d11_1.h>
#include <dxgi1_6.h>
#include <wrl/client.h>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>

namespace dia {

using Microsoft::WRL::ComPtr;

// Direct3D 11 on one graphics adapter.
struct Device {
    ComPtr<ID3D11Device1> device;
    ComPtr<ID3D11DeviceContext1> context;
    LUID adapter{};
    std::string name;
    bool software = false;          // no graphics hardware was usable

    // On the given adapter. Null or not working: on Windows' first choice, then in software.
    static std::unique_ptr<Device> create(IDXGIAdapter1* adapter);

    // UIs on several threads share a device, but its context only works for one at a time. Whoever uses it holds this.
    [[nodiscard]] std::unique_lock<std::recursive_mutex> turn() const { return std::unique_lock(mutex_); }

    bool lost() const { return device->GetDeviceRemovedReason() != S_OK; }

    // Writes what Direct3D's debug layer has complained about to stderr. Only debug builds have that layer.
    void print_complaints() const;

private:
    mutable std::recursive_mutex mutex_;
};

// The adapter that drives a monitor. Drawing on another one means that Windows has to copy each frame across.
ComPtr<IDXGIAdapter1> adapter_of_monitor(HMONITOR monitor);
ComPtr<IDXGIAdapter1> adapter_by_number(uint32_t number);

}  // namespace dia
