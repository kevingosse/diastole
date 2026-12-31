#include "pool.h"

namespace dia {

TexturePool::Texture* TexturePool::take(const Device& device, uint32_t width, uint32_t height) {
    auto size = [](const Texture& t) { return uint64_t(t.width) * t.height; };
    Texture* best = nullptr;
    for (const auto& texture : textures_) {
        if (!texture->taken && texture->width >= width && texture->height >= height && (!best || size(*texture) < size(*best)))
            best = texture.get();
    }
    // A much larger one would only stay in memory because of this small layer.
    if (best && size(*best) > 4 * (uint64_t(width) * height + 128 * 128))
        best = nullptr;
    if (!best) {
        // Layers often change their size a little from frame to frame.
        auto rounded = [](uint32_t length) { return std::min((length + 63) / 64 * 64, UINT(D3D11_REQ_TEXTURE2D_U_OR_V_DIMENSION)); };
        auto made = std::make_unique<Texture>();
        made->width = rounded(width);
        made->height = rounded(height);
        if (made->width < width || made->height < height)
            return nullptr;
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = made->width;
        desc.Height = made->height;
        desc.MipLevels = 1;
        desc.ArraySize = 1;
        desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;       // like the window, so that pixels can be copied
        desc.SampleDesc.Count = 1;
        desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
        if (FAILED(device.device->CreateTexture2D(&desc, nullptr, &made->texture))
            || FAILED(device.device->CreateRenderTargetView(made->texture.Get(), nullptr, &made->target))
            || FAILED(device.device->CreateShaderResourceView(made->texture.Get(), nullptr, &made->view)))
            return nullptr;
        best = made.get();
        textures_.push_back(std::move(made));
    }
    best->taken = true;
    best->unused_frames = 0;
    taken_.push_back(best);
    return best;
}

void TexturePool::give_back(size_t keep) {
    while (taken_.size() > keep) {
        taken_.back()->taken = false;
        taken_.pop_back();
    }
}

void TexturePool::end_frame() {
    constexpr uint32_t PATIENCE = 120;      // frames
    give_back(0);
    std::erase_if(textures_, [](const auto& texture) { return ++texture->unused_frames > PATIENCE; });
}

void TexturePool::clear() {
    taken_.clear();
    textures_.clear();
}

uint64_t TexturePool::bytes() const {
    uint64_t sum = 0;
    for (const auto& texture : textures_)
        sum += uint64_t(texture->width) * texture->height * 4;
    return sum;
}

}  // namespace dia
