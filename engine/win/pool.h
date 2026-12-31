#pragma once
#include "device.h"
#include <memory>
#include <vector>

namespace dia {

// Textures for layers and filters. They stay for the next frame, and go when they haven't been needed for a while.
class TexturePool {
public:
    struct Texture {
        ComPtr<ID3D11Texture2D> texture;
        ComPtr<ID3D11RenderTargetView> target;
        ComPtr<ID3D11ShaderResourceView> view;
        uint32_t width = 0, height = 0;
        uint32_t unused_frames = 0;
        bool taken = false;
    };

    // At least this large, with undefined contents. Null if it can't be made.
    Texture* take(const Device& device, uint32_t width, uint32_t height);
    // Textures are given back in the opposite order: give_back(n) keeps the first n that were taken.
    size_t taken() const { return taken_.size(); }
    void give_back(size_t keep);

    void end_frame();
    void clear();
    uint64_t bytes() const;

private:
    std::vector<std::unique_ptr<Texture>> textures_;
    std::vector<Texture*> taken_;
};

}  // namespace dia
