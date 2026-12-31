// Checks what needs a real window: starting, presenting, partial redraws, resizing, child windows, a lost device, calls
// from two threads, and that nothing runs between frames. The windows lie beyond all monitors.
//
//   dia_win_window_tests [adapter]
#include "canvas.h"
#include "hidden_window.h"
#include "make_gpu.h"
#include "scenes.h"
#include <dwmapi.h>
#include <dxgi1_2.h>
#include <wrl/client.h>
#include <algorithm>
#include <atomic>
#include <functional>
#include <mutex>
#include <random>
#include <string>
#include <thread>

using namespace test;

namespace {

int failures = 0;
std::optional<uint32_t> adapter;

void check(bool ok, const std::string& what) {
    if (!ok) {
        std::printf("wrong: %s\n", what.c_str());
        failures++;
    }
}

using Drawing = std::function<void(Canvas&)>;

// A dia_gpu, for a window or off screen.
class Screen {
public:
    Screen(HWND window, uint32_t width, uint32_t height)
        : gpu_(adapter ? dia_gpu_create_on_adapter(*adapter, window, width, height) : dia_gpu_create(window, width, height)),
          width_(width), height_(height) {}

    dia_gpu* gpu() const { return gpu_.get(); }
    const dia_platform& platform() const { return *dia_gpu_platform(gpu_.get()); }

    void resize(uint32_t width, uint32_t height) {
        width_ = width;
        height_ = height;
        dia_gpu_resize(gpu_.get(), width, height);
    }

    // Waits for its turn like a frame loop does, unless it's impatient. damage: what has changed since the last frame.
    // None: everything.
    int draw(const Drawing& drawing, const Rect& damage = {}, Color background = WHITE, bool impatient = false) {
        // It takes one within a refresh, but only a few a second while the monitors are off.
        check(impatient || dia_gpu_wait(gpu_.get(), nullptr, 5000) != 0, "the screen doesn't take the last frame");
        HiddenWindow::handle_messages();
        platform().begin_frame(platform().self);
        Canvas canvas(platform(), float(width_), float(height_), 1, background);
        drawing(canvas);
        dia_frame frame = canvas.frame();
        const float values[] = { damage.x, damage.y, damage.w, damage.h };
        std::ranges::copy(values, frame.damage);
        return dia_gpu_render(gpu_.get(), &frame);
    }

    Bitmap picture() const {
        Bitmap bitmap = make_bitmap(width_, height_);
        check(dia_gpu_read_pixels(gpu_.get(), bitmap.rgba.data()) != 0, "the pixels can't be read");
        return bitmap;
    }

private:
    Gpu gpu_;
    uint32_t width_, height_;
};

// What Windows shows in a window, child windows included.
Bitmap shown(HWND window) {
    RECT rect;
    GetClientRect(window, &rect);
    BITMAPINFO info{ { sizeof(BITMAPINFOHEADER), rect.right, -rect.bottom, 1, 32, BI_RGB } };
    void* bits = nullptr;
    const HDC memory = CreateCompatibleDC(nullptr);
    const HBITMAP section = CreateDIBSection(memory, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    const HGDIOBJ before = SelectObject(memory, section);
    // Windows doesn't care much for windows beyond the monitors: the first picture can still be the frame before.
    constexpr UINT RENDER_FULL_CONTENT = 2;             // PW_RENDERFULLCONTENT: also what DirectComposition shows
    for (int i = 0; i < 3; i++) {
        check(PrintWindow(window, memory, PW_CLIENTONLY | RENDER_FULL_CONTENT) != FALSE, "PrintWindow");
        DwmFlush();
    }
    GdiFlush();
    Bitmap bitmap = make_bitmap(uint32_t(rect.right), uint32_t(rect.bottom));
    for (size_t i = 0; i < bitmap.rgba.size(); i += 4) {
        const uint8_t* from = static_cast<const uint8_t*>(bits) + i;
        const uint8_t pixel[] = { from[2], from[1], from[0], 255 };
        std::ranges::copy(pixel, bitmap.rgba.begin() + ptrdiff_t(i));
    }
    SelectObject(memory, before);
    DeleteObject(section);
    DeleteDC(memory);
    return bitmap;
}

// The largest difference between the colours of two pictures of the same size
int difference(const Bitmap& a, const Bitmap& b) {
    int worst = 0;
    for (uint32_t y = 0; y < b.height; y++) {
        for (uint32_t x = 0; x < b.width; x++) {
            for (size_t c = 0; c < 3; c++)
                worst = std::max(worst, std::abs(a.at(x, y)[c] - b.at(x, y)[c]));
        }
    }
    return worst;
}

// Windows copies the frames of a graphics card without a monitor to the card that has one. In that copy frames get
// damaged or arrive only with the next one, even if the processor made their pixels. The renderer uses such a card only
// when it's told to, so what appears on the screen isn't checked there.
bool frames_are_copied() {
    if (!adapter)
        return false;
    Microsoft::WRL::ComPtr<IDXGIFactory1> factory;
    Microsoft::WRL::ComPtr<IDXGIAdapter1> chosen;
    Microsoft::WRL::ComPtr<IDXGIOutput> monitor;
    DXGI_ADAPTER_DESC1 desc;
    const bool copied = SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))
        && SUCCEEDED(factory->EnumAdapters1(*adapter, &chosen)) && SUCCEEDED(chosen->GetDesc1(&desc))
        && !(desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) && FAILED(chosen->EnumOutputs(0, &monitor));
    if (copied)
        std::puts("This adapter has no monitor: what appears in the windows isn't checked.");
    return copied;
}

// Whether the picture is what Windows shows in the window, at (dx, dy).
bool shows(HWND window, const Bitmap& expected, uint32_t dx = 0, uint32_t dy = 0) {
    static const bool unknown = frames_are_copied();
    if (unknown)
        return true;
    const Bitmap seen = shown(window);
    for (uint32_t y = 0; y < expected.height && y + dy < seen.height; y++) {
        for (uint32_t x = 0; x < expected.width && x + dx < seen.width; x++) {
            if (!std::equal(expected.at(x, y), expected.at(x, y) + 3, seen.at(x + dx, y + dy)))
                return false;
        }
    }
    return true;
}

// Lines of one pixel show any stretching.
void draw_ruler(Canvas& canvas, uint32_t width, uint32_t height) {
    for (uint32_t x = 0; x < width; x += 7)
        canvas.box({ float(x), 0, 1, float(height) }, { .fill = rgb(0x3b82f6), .hard = true });
    for (uint32_t y = 0; y < height; y += 5)
        canvas.box({ 0, float(y), float(width), 1 }, { .fill = rgb(0xef4444, 0.5f), .hard = true });
    canvas.text(30, 30, std::to_string(width) + " x " + std::to_string(height), { .size = 24 });
}

// The driver is still being loaded when the first calls come.
void test_start() {
    HiddenWindow window(400, 300);
    { Screen never_used(window.handle(), 400, 300); }
    const Bitmap photo = [] {
        Bitmap bitmap = make_bitmap(30, 20);
        std::ranges::fill(bitmap.rgba, uint8_t(255));
        return bitmap;
    }();
    Screen screen(window.handle(), 400, 300), reference(nullptr, 400, 300);
    const dia_platform& platform = screen.platform();
    dia_glyph glyphs[8];
    const auto* text = reinterpret_cast<const uint8_t*>("Start");
    const uint32_t font = platform.font(platform.self, text, 0, 400, 100, 0);
    check(platform.shape(platform.self, font, 16, 0, text, 5, glyphs, 8) == 5, "no text before the driver is loaded");
    const std::vector<uint8_t> png = encode_png(photo);
    uint32_t width = 0, height = 0;
    const uint32_t texture = platform.image(platform.self, png.data(), png.size(), &width, &height);
    check(texture != 0 && width == 30 && height == 20, "no image before the driver is loaded");
    dia_gpu_trim(screen.gpu());
    check(dia_gpu_wait(screen.gpu(), nullptr, 0) != 0, "the first frame has to wait");
    screen.resize(380, 290);
    reference.resize(380, 290);
    const auto drawing = [](Canvas& c) { draw_ruler(c, 380, 290); };
    check(screen.draw(drawing) == DIA_GPU_DRAWN && reference.draw(drawing) == DIA_GPU_DRAWN, "the first frame isn't drawn");
    check(difference(screen.picture(), reference.picture()) == 0, "the first frame is wrong");
}

// Masks that can't be kept are there for one frame, and room is made only once in a while. Nothing is refused without a word.
void test_full_atlas() {
    Screen screen(nullptr, 200, 100);
    const dia_platform& platform = screen.platform();
    const auto generation = [&] { return platform.atlas_generation(platform.self); };
    const std::vector<uint8_t> coverage(2000 * 1000, 255);
    const auto ask = [&](uint32_t keep) {
        dia_slot slot{};
        platform.mask_slot(platform.self, 2000, 1000, coverage.data(), coverage.size(), &slot, keep);
        return slot.valid;
    };
    platform.begin_frame(platform.self);
    const uint32_t before = generation();
    int kept = 0, once = 0;
    while (kept < 100 && ask(1) == DIA_SLOT_KEPT)
        kept++;
    check(kept >= 16 && kept < 100, "this many large masks can be kept: " + std::to_string(kept));
    check(generation() == before + 1, "room was made " + std::to_string(generation() - before) + " times");
    while (once < 100 && ask(1) == DIA_SLOT_ONCE)
        once++;
    check(once >= 4 && once < 100, "this many more fit into one frame: " + std::to_string(once));
    check(dia_gpu_was_full(screen.gpu()) == 1 && dia_gpu_was_full(screen.gpu()) == 0, "the refusal isn't reported once");

    platform.begin_frame(platform.self);
    check(ask(0) == DIA_SLOT_ONCE && ask(1) == DIA_SLOT_ONCE, "the room for one frame isn't free again");
    check(generation() == before + 1, "room is made too often");
    for (int frame = 0; frame < 200; frame++)
        platform.begin_frame(platform.self);
    check(ask(1) == DIA_SLOT_KEPT && generation() == before + 2, "no room is made later");
    check(dia_gpu_was_full(screen.gpu()) == 0, "something was refused although there is room");
}

// A mask that lies outside of the picture hides everything, also when its layer is never drawn.
void test_empty_mask() {
    Screen masked(nullptr, 200, 100), empty(nullptr, 200, 100);
    const auto drawing = [](Canvas& c) {
        c.push_layer({ 0, 0, 200, 100 }, {});
        c.box({ 20, 20, 100, 60 }, { .fill = rgb(0xef4444) });
        c.push_layer({ 300, 0, 50, 50 }, { .blend = DIA_DEST_IN });
        c.box({ 300, 0, 50, 50 }, { .fill = rgb(0) });
        c.pop();
        c.pop();
    };
    check(masked.draw(drawing) == DIA_GPU_DRAWN && empty.draw([](Canvas&) {}) == DIA_GPU_DRAWN, "a masked frame isn't drawn");
    check(difference(masked.picture(), empty.picture()) == 0, "something is visible outside of a mask");
}

void test_frames() {
    HiddenWindow window(400, 300);
    Screen screen(window.handle(), 400, 300), reference(nullptr, 400, 300);
    for (int i = 0; i < 10; i++) {
        const auto drawing = [&](Canvas& c) {
            draw_ruler(c, 400, 300);
            c.box({ 20.0f * float(i), 100, 60, 60 }, { .fill = rgb(0x10b981), .radius = 12 });
        };
        check(screen.draw(drawing) == DIA_GPU_DRAWN && reference.draw(drawing) == DIA_GPU_DRAWN, "a frame isn't drawn");
        check(difference(screen.picture(), reference.picture()) == 0, "read_pixels gives another frame than the last one");
    }
    check(shows(window.handle(), reference.picture()), "the window doesn't show the last frame");
}

void test_partial_redraw() {
    constexpr uint32_t WIDTH = 700, HEIGHT = 300;
    HiddenWindow window(WIDTH, HEIGHT);
    Screen screen(window.handle(), WIDTH, HEIGHT), off_screen(nullptr, WIDTH, HEIGHT), reference(nullptr, WIDTH, HEIGHT);
    const auto step = [&](const Drawing& drawing, const Rect& damage, int tolerance, const char* what) {
        check(screen.draw(drawing, damage) == DIA_GPU_DRAWN && off_screen.draw(drawing, damage) == DIA_GPU_DRAWN
              && reference.draw(drawing) == DIA_GPU_DRAWN, "a frame isn't drawn");
        const Bitmap expected = reference.picture();
        check(difference(screen.picture(), expected) <= tolerance, std::string(what) + " in a window");
        check(difference(off_screen.picture(), expected) <= tolerance, std::string(what) + " off screen");
    };

    // One of nine boxes changes its colour in each frame, always another one.
    int colors[9] = {};
    const auto boxes = [&](Canvas& c) {
        for (int i = 0; i < 9; i++)
            c.box({ 10.5f + 75 * float(i), 20, 60, 60 }, { .fill = colors[i] ? rgb(0xf59e0b) : rgb(0x6366f1), .radius = 8 });
        c.text(12, 40, "Text that stays where it is, above all of the boxes", { .size = 22 });
    };
    step(boxes, {}, 0, "the first frame");
    for (int frame = 0; frame < 24; frame++) {
        const int i = frame * 4 % 9;
        colors[i] ^= 1;
        step(boxes, { 10 + 75 * float(i), 19, 62, 62 }, 0, "a change of colour");
    }

    // A box runs through a blurred layer, and below frosted glass and a layer with a shadow.
    const auto running = [](float x) {
        return [x](Canvas& c) {
            c.push_layer({ 0, 0, 200, 300 }, { .filters = { blur(5) } });
            c.box({ x, 100, 50, 50 }, { .fill = rgb(0xdc2626) });
            c.pop();
            c.box({ x, 180, 50, 50 }, { .fill = rgb(0x2563eb) });
            c.backdrop({ 250, 90, 180, 150 }, 16, { blur(12) });
            c.push_layer({ 480, 90, 150, 150 }, { .opacity = 0.7f, .filters = { drop_shadow(6, 8, 10, BLACK) } });
            c.box({ std::max(x, 480.0f), 150, 40, 40 }, { .fill = rgb(0x16a34a) });
            c.pop();
        };
    };
    step(running(0), {}, 0, "the first frame with filters");
    for (float x = 0; x < 600; x += 31)
        step(running(x + 31), { x, 100, 81 + std::max(0.0f, 480 - x), 130 }, 1, "a box that runs through filters");

    // Boxes jump about in and between filters of all kinds.
    std::minstd_rand random(1);
    const auto up_to = [&](int limit) { return float(int(random() % uint32_t(limit))); };
    Point at[8] = {};
    const auto jumping = [&](Canvas& c) {
        static constexpr Color COLORS[] = { rgb(0xef4444), rgb(0x3b82f6), rgb(0x22c55e), rgb(0xeab308) };
        const auto box = [&](int i) { c.box({ at[i].x, at[i].y, 50, 40 }, { .fill = COLORS[i % 4], .radius = 6 }); };
        c.push_layer({ 20, 20, 220, 130 }, { .filters = { blur(3) } });
        box(0);
        box(1);
        c.pop();
        c.push_layer({ 180, 60, 200, 170 }, { .opacity = 0.8f, .filters = { drop_shadow(4, 4, 6, BLACK), hue_rotate(40) } });
        box(2);
        box(3);
        c.pop();
        c.backdrop({ 100, 100, 310, 110 }, 12, { blur(20), saturate(1.5f) });
        box(4);
        c.push_layer({ 350, 20, 300, 250 }, { .filters = { blur(9) } });
        box(5);
        c.push_layer({ 380, 40, 200, 180 }, { .opacity = 0.5f, .filters = { blur(2) } });
        box(6);
        c.pop();
        c.pop();
        c.backdrop({ 420, 130, 200, 120 }, 0, { blur(4) });
        box(7);
    };
    step(jumping, {}, 0, "the first frame of jumping boxes");
    for (int frame = 0; frame < 150; frame++) {
        Point& moved = at[random() % 8];
        const Point to{ up_to(640), up_to(250) };
        const float left = std::min(moved.x, to.x), top = std::min(moved.y, to.y);
        const Rect damage{ left, top, std::max(moved.x, to.x) + 50 - left, std::max(moved.y, to.y) + 40 - top };
        moved = to;
        step(jumping, damage, 2, "jumping boxes");
    }
}

// The same for boxes on tilted sheets. The damage is where they appear on screen.
void test_partial_redraw_of_sheets() {
    constexpr uint32_t WIDTH = 700, HEIGHT = 400;
    Screen screen(nullptr, WIDTH, HEIGHT), reference(nullptr, WIDTH, HEIGHT);
    struct TiltedSheet { Rect rect; Tilt tilt; };
    static constexpr TiltedSheet SHEETS[] = {
        { { 40, 40, 240, 160 }, { .x = 20, .closer = 200 } },                                   // magnified
        { { 380, 30, 240, 160 }, { .x = -30, .y = 20, .z = -10 } },                             // with a blur in it
        { { 40, 200, 240, 160 }, { .y = 55, .z = 45 } },                                        // with frosted glass in it
        { { 390, 210, 240, 160 }, { .perspective = 400, .x = 35, .y = -20, .closer = -200 } },  // with a shadow
    };
    std::minstd_rand random(2);
    const auto up_to = [&](float limit) { return float(int(random() % uint32_t(limit))); };
    Point at[8] = {};
    for (size_t i = 0; i < 8; i++)
        at[i] = { SHEETS[i / 2].rect.x + 20 * float(i % 2), SHEETS[i / 2].rect.y };
    const auto drawing = [&](Canvas& c) {
        const auto box = [&](size_t i) { c.box({ at[i].x, at[i].y, 30, 20 }, { .fill = i % 2 ? rgb(0x2563eb) : rgb(0xdc2626) }); };
        for (size_t i = 0; i < std::size(SHEETS); i++) {
            const auto& [rect, tilt] = SHEETS[i];
            c.push_sheet(rect, tilt, i == 3 ? LayerStyle{ .opacity = 0.8f, .filters = { drop_shadow(5, 5, 6, BLACK) } } : LayerStyle{});
            c.box(rect, { .fill = rgb(0xfef3c7), .border = { 1, BLACK } });
            box(2 * i);
            if (i == 1)
                c.push_layer(rect, { .filters = { blur(4) } });
            box(2 * i + 1);
            c.text(rect.x + 10, rect.y + 50, "Text above the boxes", { .size = 18 });
            if (i == 1)
                c.pop();
            if (i == 2)
                c.backdrop({ rect.x + 60, rect.y + 30, 120, 100 }, 10, { blur(6) });
            c.pop();
        }
    };
    check(screen.draw(drawing) == DIA_GPU_DRAWN, "the first frame of sheets isn't drawn");
    for (int frame = 0; frame < 120; frame++) {
        const size_t i = random() % 8;
        const auto& [rect, tilt] = SHEETS[i / 2];
        const Rect before = seen({ at[i].x, at[i].y, 30, 20 }, rect, tilt);
        at[i] = { rect.x + up_to(rect.w - 30), rect.y + up_to(rect.h - 20) };
        const Rect after = seen({ at[i].x, at[i].y, 30, 20 }, rect, tilt);
        const float left = std::floor(std::min(before.x, after.x)), top = std::floor(std::min(before.y, after.y));
        const Rect damage{ left, top, std::ceil(std::max(before.x + before.w, after.x + after.w)) - left,
                           std::ceil(std::max(before.y + before.h, after.y + after.h)) - top };
        check(screen.draw(drawing, damage) == DIA_GPU_DRAWN && reference.draw(drawing) == DIA_GPU_DRAWN, "a frame of sheets isn't drawn");
        check(difference(screen.picture(), reference.picture()) <= 2, "boxes that jump about on tilted sheets");
    }
}

// Drawing parts of an unchanged picture again leaves it as it is, whatever is in it.
void test_parts_of_scenes() {
    std::minstd_rand random(3);
    const auto up_to = [&](float limit) { return float(random() % uint32_t(limit)); };
    for (const Scene& scene : scenes()) {
        Screen screen(nullptr, uint32_t(scene.width), uint32_t(scene.height));
        check(screen.draw(scene.draw, {}, scene.background) == DIA_GPU_DRAWN, "a scene isn't drawn");
        const Bitmap whole = screen.picture();
        for (int i = 0; i < 12; i++) {
            const float w = 1 + up_to(scene.width / 2), h = 1 + up_to(scene.height / 2);
            const Rect part{ up_to(scene.width - w), up_to(scene.height - h), w, h };
            check(screen.draw(scene.draw, part, scene.background) == DIA_GPU_DRAWN, "a part of a scene isn't drawn");
        }
        check(difference(screen.picture(), whole) <= 2, std::string("parts drawn again: ") + scene.name);
    }
}

void test_resizing() {
    HiddenWindow window(500, 400);
    Screen screen(window.handle(), 500, 400), reference(nullptr, 500, 400);
    for (const auto& [width, height] : { std::pair{ 500u, 400u }, { 501u, 402u }, { 900u, 640u }, { 320u, 200u }, { 1100u, 210u }, { 319u, 700u } }) {
        const std::string size = std::to_string(width) + " x " + std::to_string(height);
        window.resize(int(width), int(height));
        screen.resize(width, height);
        reference.resize(width, height);
        const auto drawing = [&](Canvas& c) { draw_ruler(c, width, height); };
        check(screen.draw(drawing) == DIA_GPU_DRAWN && reference.draw(drawing) == DIA_GPU_DRAWN, "not drawn after resizing to " + size);
        const Bitmap expected = reference.picture();
        check(difference(screen.picture(), expected) == 0, "read_pixels after resizing to " + size);
        check(shows(window.handle(), expected), "shown after resizing to " + size);
        // The next frame is late: the old one must stay as it is.
        window.resize(int(width) + 60, int(height) + 40);
        check(shows(window.handle(), expected), "stretched when the window is larger than " + size);
        window.resize(int(width) - 60, int(height) - 40);
        check(shows(window.handle(), expected), "stretched when the window is smaller than " + size);
    }
    // Buffers that were too large while the size changed shrink after a while.
    for (int i = 0; i < 70; i++)
        check(screen.draw([](Canvas& c) { draw_ruler(c, 319, 700); }) == DIA_GPU_DRAWN, "not drawn long after resizing");
    check(difference(screen.picture(), reference.picture()) == 0, "read_pixels long after resizing");
}

double milliseconds() {
    LARGE_INTEGER now, frequency;
    QueryPerformanceCounter(&now);
    QueryPerformanceFrequency(&frequency);
    return double(now.QuadPart) * 1000 / double(frequency.QuadPart);
}

// Frames that come before the screen has taken the last one, as pictures of a UI do while the monitors are off. They don't
// queue up, which would hold up everybody on the same device. The window misses them, so the next frame has to be complete.
void test_late_frames() {
    HiddenWindow window(700, 100);
    Screen screen(window.handle(), 700, 100), reference(nullptr, 700, 100);
    int colors[9] = {}, late = 0;
    const auto boxes = [&](Canvas& c) {
        for (int i = 0; i < 9; i++)
            c.box({ 10.5f + 75 * float(i), 20, 60, 60 }, { .fill = rgb(0x6366f1 + 0x2705 * colors[i]), .radius = 8 });
    };
    check(screen.draw(boxes) == DIA_GPU_DRAWN, "the first frame isn't drawn");
    for (int round = 0; round < 3; round++) {
        const double start = milliseconds();
        int result = 0;
        for (int frame = 0; frame < 100; frame++) {
            const int i = frame * 4 % 9;
            colors[i]++;
            result = screen.draw(boxes, { 10 + 75 * float(i), 19, 62, 62 }, WHITE, true);
            check(result == DIA_GPU_DRAWN || result == DIA_GPU_LATE, "an impatient frame isn't drawn");
            late += result == DIA_GPU_LATE;
        }
        reference.draw(boxes);
        const Bitmap expected = reference.picture();
        const double took = milliseconds() - start;
        check(took < 700, "another picture has to wait until the screen has taken all frames: " + std::to_string(took) + " ms");
        check(difference(screen.picture(), expected) == 0, "the last of many impatient frames is wrong");
        check(screen.draw(boxes) == DIA_GPU_DRAWN, "a patient frame after impatient ones isn't drawn");
        check(difference(screen.picture(), expected) == 0, "a patient frame after impatient ones is wrong");
        check(shows(window.handle(), expected), "the window doesn't show what it had missed");
    }
    check(late > 200, "only " + std::to_string(late) + " of 300 frames came too early");
}

// Windows doesn't say that the screen has taken a frame: the window must not stand still for good.
void test_lost_frame() {
    HiddenWindow window(300, 200);
    Screen screen(window.handle(), 300, 200), reference(nullptr, 300, 200);
    const auto drawing = [](Canvas& c) { draw_ruler(c, 300, 200); };
    check(screen.draw([](Canvas&) {}) == DIA_GPU_DRAWN, "the first frame isn't drawn");
    dia_gpu_lose_frame(screen.gpu());
    check(dia_gpu_wait(screen.gpu(), nullptr, 100) == 0 && screen.draw(drawing, {}, WHITE, true) == DIA_GPU_LATE, "the frame isn't lost");
    check(screen.draw(drawing) == DIA_GPU_DRAWN && reference.draw(drawing) == DIA_GPU_DRAWN, "nothing is drawn after a lost frame");
    check(difference(screen.picture(), reference.picture()) == 0, "the frame after a lost one is wrong");
    check(shows(window.handle(), reference.picture()), "the window doesn't show the frame after a lost one");
    check(screen.draw(drawing) == DIA_GPU_DRAWN, "it doesn't go on after a lost frame");
}

void test_child_window() {
    HiddenWindow parent(600, 400);
    {
        HiddenWindow child(300, 200, parent.handle());
        SetWindowPos(child.handle(), nullptr, 40, 30, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        Screen screen(child.handle(), 300, 200), reference(nullptr, 300, 200);
        const auto drawing = [](Canvas& c) { draw_ruler(c, 300, 200); };
        for (int i = 0; i < 3; i++)
            check(screen.draw(drawing) == DIA_GPU_DRAWN, "a child window isn't drawn");
        reference.draw(drawing);
        check(shows(parent.handle(), reference.picture(), 40, 30), "a parent doesn't show its child window");
    }
}

void test_transparent_window() {
    HiddenWindow window(200, 100);
    Screen screen(window.handle(), 200, 100);
    dia_frame frame{ 200, 100, { 0, 0, 0, 0 } };
    check(dia_gpu_render(screen.gpu(), &frame) == DIA_GPU_DRAWN, "a transparent frame isn't drawn");
    const Bitmap picture = screen.picture();
    check(std::ranges::all_of(picture.rgba, [](uint8_t value) { return value == 0; }), "a transparent frame isn't transparent");
    check(screen.draw([](Canvas& c) { draw_ruler(c, 200, 100); }) == DIA_GPU_DRAWN, "an opaque frame after a transparent one");
}

void test_lost_device() {
    HiddenWindow window(400, 300);
    Screen screen(window.handle(), 400, 300), reference(nullptr, 400, 300);
    Bitmap photo = make_bitmap(40, 40);
    for (size_t i = 0; i < photo.rgba.size(); i += 4) {
        const uint8_t pixel[] = { uint8_t(i / 25), uint8_t(i), 90, 255 };
        std::ranges::copy(pixel, photo.rgba.begin() + ptrdiff_t(i));
    }
    const auto drawing = [&](Canvas& c) {
        draw_ruler(c, 400, 300);
        c.image({ 100, 100, 120, 120 }, photo, { .radius = 20 });
        c.push_layer({ 240, 100, 120, 120 }, { .opacity = 0.5f, .filters = { blur(4) } });
        c.box({ 250, 110, 100, 100 }, { .fill = rgb(0x7c3aed) });
        c.pop();
    };
    reference.draw(drawing);
    const Bitmap expected = reference.picture();
    for (int round = 0; round < 3; round++) {
        check(screen.draw(drawing) == DIA_GPU_DRAWN && difference(screen.picture(), expected) == 0, "a frame before the loss");
        const uint32_t generation = screen.platform().atlas_generation(screen.platform().self);
        dia_gpu_lose_device(screen.gpu());
        check(screen.draw(drawing) == DIA_GPU_RESET, "the loss isn't reported");
        check(screen.platform().atlas_generation(screen.platform().self) != generation, "old slots seem to be valid");
    }
    // Only the damage is said to have changed, but the new device has nothing of the rest.
    check(screen.draw(drawing, { 0, 0, 10, 10 }) == DIA_GPU_DRAWN, "a frame after the loss");
    check(difference(screen.picture(), expected) == 0, "another picture after the loss");
    check(shows(window.handle(), expected), "the window doesn't show the frame after the loss");
}

void test_trim() {
    HiddenWindow window(300, 200);
    Screen screen(window.handle(), 300, 200), reference(nullptr, 300, 200);
    const auto drawing = [](Canvas& c) {
        draw_ruler(c, 300, 200);
        c.push_layer({ 50, 50, 100, 100 }, { .filters = { blur(4) } });
        c.box({ 60, 60, 80, 80 }, { .fill = rgb(0x7c3aed) });
        c.pop();
    };
    reference.draw(drawing);
    for (int i = 0; i < 3; i++) {
        check(screen.draw(drawing) == DIA_GPU_DRAWN && difference(screen.picture(), reference.picture()) == 0, "a frame after dia_gpu_trim");
        dia_gpu_trim(screen.gpu());
    }
}

// UIs on the same adapter share a device. Each has its own thread, and they come and go, sleep and lose the device.
void test_shared_device() {
    const auto drawing = [](int which) {
        return [which](Canvas& c) {
            draw_ruler(c, 300, 200);
            Bitmap photo = make_bitmap(40, 40);
            for (size_t i = 0; i < photo.rgba.size(); i += 4) {
                const uint8_t pixel[] = { uint8_t(i / 25), uint8_t(which * 80), uint8_t(i), 255 };
                std::ranges::copy(pixel, photo.rgba.begin() + ptrdiff_t(i));
            }
            c.image({ 20, 60, 100, 100 }, photo, { .radius = 20 });
            c.push_layer({ 140, 50, 120, 120 }, { .opacity = 0.5f, .filters = { blur(float(2 + which)) } });
            c.box({ 150, 60, 100, 100 }, { .fill = rgb(0x7c3aed + 0x2000 * uint32_t(which)) });
            c.pop();
        };
    };
    std::atomic<int> wrong = 0;
    const auto live = [&](int which) {
        Screen reference(nullptr, 300, 200);
        reference.draw(drawing(which));
        const Bitmap expected = reference.picture();
        for (int life = 0; life < 4; life++) {
            HiddenWindow window(300, 200);
            Screen screen(window.handle(), 300, 200);
            for (int frame = 0; frame < 12; frame++) {
                if (frame == 5 && which == 1)
                    dia_gpu_trim(screen.gpu());
                if (frame == 8 && which == 2 && life == 1)
                    dia_gpu_lose_device(screen.gpu());
                while (screen.draw(drawing(which)) != DIA_GPU_DRAWN) {}
                wrong += difference(screen.picture(), expected) != 0;
            }
        }
    };
    std::vector<std::thread> threads;
    for (int which = 0; which < 3; which++)
        threads.emplace_back(live, which);
    for (std::thread& thread : threads)
        thread.join();
    check(wrong == 0, std::to_string(wrong) + " frames of UIs on a shared device are wrong");
}

// One thread draws, the other one shapes text and loads images. A lock keeps the calls apart.
void test_two_threads() {
    HiddenWindow window(400, 300);
    Screen screen(window.handle(), 400, 300);
    std::mutex lock;
    bool stop = false;
    std::string problem;
    std::thread other([&] {
        const dia_platform& p = screen.platform();
        const Bitmap picture = make_bitmap(64, 64);
        for (int i = 0;; i++) {
            const std::lock_guard guard(lock);
            if (stop)
                break;
            const std::string text = "Text from another thread, " + std::to_string(i) + " \xe6\x97\xa5\xe6\x9c\xac";
            const std::string families = i % 2 ? "Segoe UI" : "Georgia";
            const auto bytes = [](const std::string& s) { return reinterpret_cast<const uint8_t*>(s.data()); };
            const uint32_t font = p.font(p.self, bytes(families), families.size(), 400, 100, 0);
            dia_glyph glyphs[100];
            if (p.shape(p.self, font, 16, 0, bytes(text), text.size(), glyphs, 100) == 0)
                problem = "text can't be shaped on another thread";
            const std::vector<uint8_t> png = encode_png(picture);
            uint32_t width = 0, height = 0;
            const uint32_t image = p.image(p.self, png.data(), png.size(), &width, &height);
            if (image == 0 || width != 64)
                problem = "an image can't be loaded on another thread";
            p.image_free(p.self, image);
        }
    });
    for (int i = 0; i < 60; i++) {
        dia_gpu_wait(screen.gpu(), nullptr, 1000);
        const std::lock_guard guard(lock);
        screen.platform().begin_frame(screen.platform().self);
        Canvas canvas(screen.platform(), 400, 300, 1);
        draw_ruler(canvas, 400, 300);
        const dia_frame frame = canvas.frame();
        check(dia_gpu_render(screen.gpu(), &frame) == DIA_GPU_DRAWN, "a frame while another thread shapes text");
    }
    {
        const std::lock_guard guard(lock);
        stop = true;
    }
    other.join();
    check(problem.empty(), problem);
}

double process_milliseconds() {
    FILETIME created, ended, kernel, user;
    GetProcessTimes(GetCurrentProcess(), &created, &ended, &kernel, &user);
    const auto ticks = [](FILETIME t) { return double(uint64_t(t.dwHighDateTime) << 32 | t.dwLowDateTime); };
    return (ticks(kernel) + ticks(user)) / 1e4;
}

void test_idle() {
    HiddenWindow window(400, 300);
    Screen screen(window.handle(), 400, 300);
    for (int i = 0; i < 5; i++)
        screen.draw([](Canvas& c) { draw_ruler(c, 400, 300); });
    Sleep(300);
    const double before = process_milliseconds();
    Sleep(1500);
    const double busy = process_milliseconds() - before;
    check(busy < 16, "the process is busy without a frame: " + std::to_string(busy) + " ms in 1.5 s");
}

}  // namespace

int main(int argc, char** argv) {
    if (argc > 1)
        adapter = uint32_t(std::atoi(argv[1]));
    make_gpu(adapter, nullptr, 16, 16);     // or there is nothing to test
    test_start();
    test_empty_mask();
    test_full_atlas();
    test_frames();
    test_partial_redraw();
    test_partial_redraw_of_sheets();
    test_parts_of_scenes();
    test_resizing();
    test_late_frames();
    test_lost_frame();
    test_child_window();
    test_transparent_window();
    test_lost_device();
    test_trim();
    test_shared_device();
    test_two_threads();
    test_idle();
    std::printf(failures ? "%d wrong\n" : "All passed\n", failures);
    return failures != 0;
}
