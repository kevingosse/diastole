#pragma once
#include "device.h"
#include "dia_gpu.h"
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace dia {

// Which parts of a texture are taken. Shelves of slots with similar heights divide it from top to bottom.
class Shelves {
public:
    struct Place { uint32_t x, y; };

    void reset(uint32_t width, uint32_t height);
    void enlarge(uint32_t width, uint32_t height);
    // Kept slots fill the texture from the top, down to keep_limit. The others fill it from the bottom, where
    // release_temporary leaves one large free space again.
    std::optional<Place> place(uint32_t w, uint32_t h, bool keep, uint32_t keep_limit);
    void release_temporary();

    uint32_t width() const { return width_; }
    uint32_t height() const { return height_; }

private:
    struct Shelf {
        uint32_t top, height;
        uint32_t used = 0;          // from the left. 0: the shelf is free, and can be divided
        bool keep = false;
    };
    std::optional<Place> place_beside(uint32_t w, uint32_t h, bool keep, uint32_t max_height);
    void join_free();

    std::vector<Shelf> shelves_;    // from top to bottom, without gaps
    uint32_t width_ = 0, height_ = 0;
};

// Textures with many small pictures in them: glyphs and masks.
class Atlas {
public:
    enum Page : uint16_t { COVERAGE = 0, COLOR = 1 };

    // Slots from before are gone.
    void use(const Device* device);

    // Copies a picture into the atlas. Leaves left and top of the slot at 0. With `keep`, it's kept if there is room.
    dia_slot add(Page page, uint32_t w, uint32_t h, const uint8_t* texels, bool keep);

    // Reserves a slot of the coverage page for a line. Renderer::draw_lines draws the pieces into it.
    dia_slot add_line(uint32_t w, uint32_t h, std::span<const dia_piece> pieces, bool keep);
    struct Line { D3D11_RECT area; uint32_t pieces; bool keep; };
    std::span<const Line> lines() const { return lines_; }              // not drawn yet
    std::span<const dia_piece> pieces() const { return pieces_; }       // of all of them, one after the other
    void forget_lines();
    ID3D11RenderTargetView* target() const { return pages_[COVERAGE].target.Get(); }
    uint32_t width() const { return pages_[COVERAGE].shelves.width(); }
    uint32_t height() const { return pages_[COVERAGE].shelves.height(); }

    void begin_frame();             // slots that were not to be kept end here
    // Whether something had no room since the last call.
    bool take_refusal() { return std::exchange(refused_, false); }
    uint32_t generation() const { return generation_; }
    ID3D11ShaderResourceView* view(Page page) const { return pages_[page].view.Get(); }
    // 1 / size
    void texel_size(Page page, float (&size)[2]) const;
    uint64_t bytes() const;

private:
    struct Texture {
        ComPtr<ID3D11Texture2D> texture;
        ComPtr<ID3D11ShaderResourceView> view;
        ComPtr<ID3D11RenderTargetView> target;      // only for coverage
        Shelves shelves;
    };
    dia_slot reserve(Page page, uint32_t w, uint32_t h, bool keep);
    std::optional<Shelves::Place> find(Page page, uint32_t w, uint32_t h, bool keep);
    bool enlarge(Page page, uint32_t w, uint32_t h, bool keep);
    bool allocate(Page page, uint32_t width, uint32_t height);
    void clean_up();

    const Device* device_ = nullptr;
    Texture pages_[2];
    std::vector<Line> lines_;
    std::vector<dia_piece> pieces_;
    uint32_t generation_ = 1;
    uint32_t may_clean_in_ = 0;     // frames
    bool refused_ = false;
};

}  // namespace dia
