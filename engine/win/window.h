#pragma once
#include "area.h"
#include "device.h"
#include <dcomp.h>
#include <memory>

namespace dia {

// The swap chain of a window, shown through DirectComposition. This works in a child window of another program's
// window, and the picture is never stretched.
class Window {
public:
    static std::unique_ptr<Window> create(const Device& device, uint32_t width, uint32_t height, bool transparent);
    ~Window();
    Window(const Window&) = delete;

    // Shows the swap chain in a window, unless it's already there.
    bool attach(HWND hwnd);
    // False if the buffers are gone. bindings_lost: the context was reset on the way.
    bool resize(uint32_t width, uint32_t height, bool& bindings_lost);
    bool transparent() const { return transparent_; }
    // The whole buffer. While the window's size changes it's larger than the window: what lies beyond is cut off, and is
    // the first thing to be seen when the window grows. So it has to be drawn as well, if only with the background.
    Area area() const { return { 0, 0, int32_t(buffer_width_), int32_t(buffer_height_) }; }

    ID3D11Texture2D* texture() const { return texture_.Get(); }
    ID3D11RenderTargetView* view() const { return view_.Get(); }
    // The buffer that is drawn next still shows an older frame, so more than the change is out of date.
    Area stale(Area changed) const;
    // Only after the screen has taken the last frame.
    HRESULT present(Area changed);
    ComPtr<ID3D11Texture2D> presented() const;  // for reading

    // True as soon as the screen has taken the last frame. False after some time, or when `other` is ready.
    bool wait(HANDLE other, DWORD milliseconds);
    // For how many ms it hasn't taken it.
    ULONGLONG waited() const { return on_the_way_ ? GetTickCount64() - presented_at_ : 0; }
    // For tests: the screen never says that it has taken the last frame.
    void lose_frame() const { WaitForSingleObject(ready_, INFINITE); }

private:
    // One that is shown, one that waits to be shown, and one to draw into. With two, the GPU can't start on a frame
    // until the monitor has finished the one before, and everything appears a frame later.
    static constexpr UINT BUFFERS = 3;

    explicit Window(const Device& device) : device_(device) {}
    bool open_buffer();
    bool resize_buffers(uint32_t width, uint32_t height, bool& bindings_lost);

    const Device& device_;
    ComPtr<IDXGISwapChain2> chain_;
    ComPtr<IDCompositionDevice> composition_;
    ComPtr<IDCompositionTarget> target_;
    ComPtr<IDCompositionVisual> visual_;
    ComPtr<ID3D11Texture2D> texture_;
    ComPtr<ID3D11RenderTargetView> view_;
    HANDLE ready_ = nullptr;                            // counts one up when the screen takes a frame
    bool on_the_way_ = false;                           // it hasn't taken the last one yet
    ULONGLONG presented_at_ = 0;
    bool transparent_ = false;
    uint32_t width_ = 0, height_ = 0;                   // of the window
    uint32_t buffer_width_ = 0, buffer_height_ = 0;
    uint32_t frames_since_resize_ = 0;
    // Of the last frames, newest first. Everything, for buffers that have never been drawn.
    Area changes_[BUFFERS - 1];
    bool presented_ = false;                            // since the buffers were made
};

}  // namespace dia
