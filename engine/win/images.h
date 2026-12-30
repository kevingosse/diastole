#pragma once
#include "device.h"
#include <vector>

namespace dia {

// Decoded pictures as textures. The original bytes are kept too, to make the texture again after a change of device.
class Images {
public:
    void use(const Device* device);

    // Returns a number for the picture, or 0 if it can't be decoded.
    uint32_t add(const uint8_t* bytes, size_t length, uint32_t* width, uint32_t* height);
    void remove(uint32_t number);
    ID3D11ShaderResourceView* view(uint32_t number);
    uint64_t bytes() const;

private:
    struct Image {
        std::vector<uint8_t> encoded;       // empty: this number is free
        ComPtr<ID3D11ShaderResourceView> view;
        uint32_t width = 0, height = 0;
        bool tried = false;                 // to make the texture on this device
    };
    // False if the bytes are not a picture. Without a working device only the size is found out.
    bool decode(Image& image);

    const Device* device_ = nullptr;
    std::vector<Image> images_;             // number - 1
};

}  // namespace dia
