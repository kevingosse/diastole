// Stands in for d3d11.dll next to a copy of the app: a PC where Direct3D doesn't work at all, not even in software.
#include <windows.h>

// Callers on x64 clean up after themselves, so it doesn't matter that nothing is said about parameters here.
extern "C" HRESULT no_device() { return DXGI_ERROR_UNSUPPORTED; }
#pragma comment(linker, "/EXPORT:D3D11CreateDevice=no_device")
#pragma comment(linker, "/EXPORT:D3D11CreateDeviceAndSwapChain=no_device")
#pragma comment(linker, "/EXPORT:D3D11CoreCreateDevice=no_device")
