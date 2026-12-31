#include "atlas.h"
#include <algorithm>
#include <cmath>

namespace dia {
namespace {

struct PageLimits {
    DXGI_FORMAT format;
    uint32_t texel_bytes;
    uint32_t width, height;             // to start with
    uint32_t max_width, max_height;
    uint32_t keep_height;               // the rest is only for slots that live for one frame
};
constexpr PageLimits LIMITS[2] = {
    { DXGI_FORMAT_R8_UNORM, 1, 2048, 256, 4096, 8192, 4096 },
    { DXGI_FORMAT_R8G8B8A8_UNORM, 4, 512, 128, 2048, 4096, 4096 },
};

// After a cleanup, everything on the screen is drawn into the atlas again. A UI that needs more room than there is would do
// that in every frame. So there are at least this many frames between two of them.
constexpr uint32_t REST = 120;

// Slots of nearly the same height share a shelf.
uint32_t shelf_height(uint32_t h) {
    uint32_t step = h < 64 ? 4 : 16;
    return (h + step - 1) / step * step;
}

}  // namespace

void Shelves::reset(uint32_t width, uint32_t height) {
    width_ = width;
    height_ = height;
    shelves_.assign(1, { 0, height });
}

void Shelves::enlarge(uint32_t width, uint32_t height) {
    if (height > height_)
        shelves_.push_back({ height_, height - height_ });
    width_ = width;
    height_ = height;
    join_free();
}

std::optional<Shelves::Place> Shelves::place_beside(uint32_t w, uint32_t h, bool keep, uint32_t max_height) {
    for (Shelf& shelf : shelves_) {
        if (shelf.used && shelf.keep == keep && shelf.height >= h && shelf.height <= max_height && shelf.used + w <= width_) {
            const Place place{ shelf.used, shelf.top };
            shelf.used += w;
            return place;
        }
    }
    return std::nullopt;
}

std::optional<Shelves::Place> Shelves::place(uint32_t w, uint32_t h, bool keep, uint32_t keep_limit) {
    if (w == 0 || h == 0 || w > width_)
        return std::nullopt;
    const uint32_t height = shelf_height(h);
    if (std::optional<Place> place = place_beside(w, h, keep, height))
        return place;

    // Divide a free shelf: the first one for slots to keep, the last one for the others.
    size_t room = shelves_.size();
    for (size_t i = 0; i < shelves_.size(); i++) {
        const Shelf& shelf = shelves_[i];
        if (!shelf.used && shelf.height >= height && (!keep || shelf.top + height <= keep_limit)) {
            room = i;
            if (keep)
                break;
        }
    }
    if (room == shelves_.size())
        return place_beside(w, h, keep, 2 * height);        // better a wasteful place than a larger texture

    Shelf& free = shelves_[room];
    const Shelf taken{ keep ? free.top : free.top + free.height - height, height, w, keep };
    free.height -= height;
    if (keep)
        free.top += height;
    if (free.height == 0)
        free = taken;
    else
        shelves_.insert(shelves_.begin() + ptrdiff_t(keep ? room : room + 1), taken);
    return Place{ 0, taken.top };
}

void Shelves::release_temporary() {
    bool any = false;
    for (Shelf& shelf : shelves_) {
        if (shelf.used && !shelf.keep) {
            shelf.used = 0;
            any = true;
        }
    }
    if (any)
        join_free();
}

void Shelves::join_free() {
    size_t last = 0;
    for (size_t i = 1; i < shelves_.size(); i++) {
        if (!shelves_[last].used && !shelves_[i].used)
            shelves_[last].height += shelves_[i].height;
        else
            shelves_[++last] = shelves_[i];
    }
    shelves_.resize(last + 1);
}

void Atlas::use(const Device* device) {
    if (pages_[COVERAGE].texture || pages_[COLOR].texture)
        generation_++;
    for (Texture& page : pages_)
        page = {};
    forget_lines();
    device_ = device;
    may_clean_in_ = 0;
}

void Atlas::clean_up() {
    for (Texture& page : pages_)
        page.shelves.reset(page.shelves.width(), page.shelves.height());
    forget_lines();
    may_clean_in_ = REST;
    generation_++;
}

void Atlas::begin_frame() {
    if (may_clean_in_)
        may_clean_in_--;
    for (Texture& page : pages_)
        page.shelves.release_temporary();
    // Lines of a frame that was never drawn. Those to keep still have to be.
    size_t kept = 0, from = 0, to = 0;
    for (const Line line : lines_) {
        if (line.keep) {
            std::copy_n(pieces_.begin() + ptrdiff_t(from), line.pieces, pieces_.begin() + ptrdiff_t(to));
            to += line.pieces;
            lines_[kept++] = line;
        }
        from += line.pieces;
    }
    lines_.resize(kept);
    pieces_.resize(to);
}

void Atlas::forget_lines() {
    lines_.clear();
    pieces_.clear();
}

bool Atlas::allocate(Page page, uint32_t width, uint32_t height) {
    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = width;
    desc.Height = height;
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Format = LIMITS[page].format;
    desc.SampleDesc.Count = 1;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE | (page == COVERAGE ? D3D11_BIND_RENDER_TARGET : 0);
    ComPtr<ID3D11Texture2D> texture;
    ComPtr<ID3D11ShaderResourceView> view;
    ComPtr<ID3D11RenderTargetView> target;
    if (FAILED(device_->device->CreateTexture2D(&desc, nullptr, &texture))
        || FAILED(device_->device->CreateShaderResourceView(texture.Get(), nullptr, &view))
        || (page == COVERAGE && FAILED(device_->device->CreateRenderTargetView(texture.Get(), nullptr, &target))))
        return false;
    Texture& old = pages_[page];
    if (old.texture) {
        const auto turn = device_->turn();
        device_->context->CopySubresourceRegion(texture.Get(), 0, 0, 0, 0, old.texture.Get(), 0, nullptr);
        old.shelves.enlarge(width, height);
    } else {
        old.shelves.reset(width, height);
    }
    old.texture = texture;
    old.view = view;
    old.target = target;
    return true;
}

// Makes room for a slot of this size. Older slots keep their place, in whichever direction the texture grows.
bool Atlas::enlarge(Page page, uint32_t w, uint32_t h, bool keep) {
    const PageLimits& limits = LIMITS[page];
    const Shelves& shelves = pages_[page].shelves;
    uint32_t width = w > std::max(shelves.width(), limits.width) ? limits.max_width : std::max(shelves.width(), limits.width);
    const uint32_t max_height = keep ? limits.keep_height : limits.max_height;
    uint32_t height = std::max(shelves.height(), limits.height);
    if (width == shelves.width()) {
        while (height < shelves.height() + h && height < max_height)
            height *= 2;
        if (height == shelves.height())
            width = limits.max_width;
    }
    return (width > shelves.width() || height > shelves.height()) && allocate(page, width, height);
}

std::optional<Shelves::Place> Atlas::find(Page page, uint32_t w, uint32_t h, bool keep) {
    const PageLimits& limits = LIMITS[page];
    if (h > (keep ? limits.keep_height : limits.max_height))
        return std::nullopt;
    std::optional<Shelves::Place> place;
    while (!(place = pages_[page].shelves.place(w, h, keep, limits.keep_height)) && enlarge(page, w, h, keep)) {}
    return place;
}

// What can't be kept is there for one frame at least.
dia_slot Atlas::reserve(Page page, uint32_t w, uint32_t h, bool keep) {
    if (w == 0 || h == 0)
        return {};
    const auto slot = [&](Shelves::Place at, dia_valid valid) {
        return dia_slot{ uint16_t(at.x), uint16_t(at.y), uint16_t(w), uint16_t(h), 0, 0, page, uint16_t(valid) };
    };
    if (device_ && w <= LIMITS[page].max_width) {
        std::optional<Shelves::Place> place;
        if (keep) {
            place = find(page, w, h, true);
            if (!place && !may_clean_in_ && !device_->lost()) {
                clean_up();
                place = find(page, w, h, true);
            }
            if (place)
                return slot(*place, DIA_SLOT_KEPT);
        }
        if ((place = find(page, w, h, false)))
            return slot(*place, DIA_SLOT_ONCE);
    }
    refused_ = true;
    return { .valid = DIA_SLOT_FULL };
}

dia_slot Atlas::add(Page page, uint32_t w, uint32_t h, const uint8_t* texels, bool keep) {
    const dia_slot slot = reserve(page, w, h, keep);
    if (slot.w == 0)
        return slot;
    const D3D11_BOX box{ slot.x, slot.y, 0, slot.x + w, slot.y + h, 1 };
    const auto turn = device_->turn();
    device_->context->UpdateSubresource(pages_[page].texture.Get(), 0, &box, texels, w * LIMITS[page].texel_bytes, 0);
    return slot;
}

// Not a number, infinite or huge values make Windows' software renderer crash.
static bool is_sane(const dia_piece& piece) {
    const float values[] = { piece.x, piece.y, piece.ux, piece.uy, piece.length, piece.half, piece.turn_in, piece.turn_out };
    return std::ranges::all_of(values, [](float value) { return std::abs(value) <= 1e6f; });
}

dia_slot Atlas::add_line(uint32_t w, uint32_t h, std::span<const dia_piece> pieces, bool keep) {
    const dia_slot slot = reserve(COVERAGE, w, h, keep);
    if (slot.w == 0)
        return slot;
    const size_t before = pieces_.size();
    for (dia_piece piece : pieces) {
        if (!is_sane(piece))
            continue;
        if (piece.slot[2] == 0) {
            piece.slot[2] = slot.w;
            piece.slot[3] = slot.h;
        } else if (piece.slot[0] + piece.slot[2] > slot.w || piece.slot[1] + piece.slot[3] > slot.h) {
            continue;
        }
        piece.slot[0] += slot.x;
        piece.slot[1] += slot.y;
        pieces_.push_back(piece);
    }
    const D3D11_RECT area{ LONG(slot.x), LONG(slot.y), LONG(slot.x + w), LONG(slot.y + h) };
    lines_.push_back({ area, uint32_t(pieces_.size() - before), slot.valid == DIA_SLOT_KEPT });
    return slot;
}

void Atlas::texel_size(Page page, float (&size)[2]) const {
    const Shelves& shelves = pages_[page].shelves;
    size[0] = shelves.width() ? 1.0f / shelves.width() : 0;
    size[1] = shelves.height() ? 1.0f / shelves.height() : 0;
}

uint64_t Atlas::bytes() const {
    uint64_t sum = 0;
    for (int page = 0; page < 2; page++)
        sum += uint64_t(pages_[page].shelves.width()) * pages_[page].shelves.height() * LIMITS[page].texel_bytes;
    return sum;
}

}  // namespace dia
