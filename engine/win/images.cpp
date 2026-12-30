#include "images.h"
#include <combaseapi.h>
#include <wincodec.h>
#include <algorithm>
#include <cmath>

namespace dia {
namespace {

// Decoding needs COM, which the calling thread doesn't have to set up.
class ComScope {
public:
    ComScope() { CoIncrementMTAUsage(&cookie_); }
    ~ComScope() { if (cookie_) CoDecrementMTAUsage(cookie_); }
    ComScope(const ComScope&) = delete;
private:
    CO_MTA_USAGE_COOKIE cookie_ = nullptr;
};

// Cameras store the picture as the sensor saw it, and note how to turn it. Browsers follow the note.
WICBitmapTransformOptions orientation(IWICBitmapFrameDecode& frame) {
    constexpr WICBitmapTransformOptions BY_EXIF[] = {
        WICBitmapTransformRotate0, WICBitmapTransformRotate0, WICBitmapTransformFlipHorizontal,
        WICBitmapTransformRotate180, WICBitmapTransformFlipVertical,
        WICBitmapTransformOptions(WICBitmapTransformRotate90 | WICBitmapTransformFlipHorizontal),
        WICBitmapTransformRotate90,
        WICBitmapTransformOptions(WICBitmapTransformRotate270 | WICBitmapTransformFlipHorizontal),
        WICBitmapTransformRotate270 };
    ComPtr<IWICMetadataQueryReader> metadata;
    PROPVARIANT value;
    PropVariantInit(&value);
    if (FAILED(frame.GetMetadataQueryReader(&metadata))
        || FAILED(metadata->GetMetadataByName(L"System.Photo.Orientation", &value)))
        return WICBitmapTransformRotate0;
    const uint32_t exif = value.vt == VT_UI2 ? value.uiVal : 1;
    PropVariantClear(&value);
    return exif < std::size(BY_EXIF) ? BY_EXIF[exif] : WICBitmapTransformRotate0;
}

}  // namespace

void Images::use(const Device* device) {
    device_ = device;
    for (Image& image : images_) {
        image.view = nullptr;
        image.tried = false;
    }
}

uint32_t Images::add(const uint8_t* bytes, size_t length, uint32_t* width, uint32_t* height) {
    Image image;
    image.encoded.assign(bytes, bytes + length);
    const bool usable = decode(image);
    *width = image.width;
    *height = image.height;
    if (!usable)
        return 0;
    for (size_t i = 0; i < images_.size(); i++) {
        if (images_[i].encoded.empty()) {
            images_[i] = std::move(image);
            return uint32_t(i + 1);
        }
    }
    images_.push_back(std::move(image));
    return uint32_t(images_.size());
}

void Images::remove(uint32_t number) {
    if (number >= 1 && number <= images_.size())
        images_[number - 1] = {};
}

ID3D11ShaderResourceView* Images::view(uint32_t number) {
    if (number < 1 || number > images_.size())
        return nullptr;
    Image& image = images_[number - 1];
    if (!image.view && !image.tried && device_ && !image.encoded.empty())
        decode(image);
    return image.view.Get();
}

bool Images::decode(Image& image) {
    image.tried = device_ != nullptr;
    ComScope com;
    ComPtr<IWICImagingFactory> factory;
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICBitmapFrameDecode> frame;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory)))
        || FAILED(factory->CreateStream(&stream))
        || FAILED(stream->InitializeFromMemory(image.encoded.data(), DWORD(image.encoded.size())))
        || FAILED(factory->CreateDecoderFromStream(stream.Get(), nullptr, WICDecodeMetadataCacheOnDemand, &decoder))
        || FAILED(decoder->GetFrame(0, &frame)))
        return false;

    ComPtr<IWICBitmapSource> picture = frame;
    UINT width = 0, height = 0;
    picture->GetSize(&width, &height);
    if (width == 0 || height == 0)
        return false;
    // Textures have a limit, and no picture needs more than 256 MB.
    constexpr double LARGEST = D3D11_REQ_TEXTURE2D_U_OR_V_DIMENSION, MOST_PIXELS = 1 << 26;
    if (const double shrink = std::min(LARGEST / std::max(width, height), std::sqrt(MOST_PIXELS / width / height)); shrink < 1) {
        ComPtr<IWICBitmapScaler> scaler;
        if (FAILED(factory->CreateBitmapScaler(&scaler))
            || FAILED(scaler->Initialize(picture.Get(), std::max(1u, UINT(width * shrink)), std::max(1u, UINT(height * shrink)),
                                         WICBitmapInterpolationModeFant)))
            return false;
        picture = scaler;
    }
    ComPtr<IWICFormatConverter> converter;
    if (FAILED(factory->CreateFormatConverter(&converter))
        || FAILED(converter->Initialize(picture.Get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0,
                                        WICBitmapPaletteTypeCustom)))
        return false;
    picture = converter;
    if (const WICBitmapTransformOptions turn = orientation(*frame.Get()); turn != WICBitmapTransformRotate0) {
        // Turning reads its source in an unusual order, which is very slow without a copy.
        ComPtr<IWICBitmap> copy;
        ComPtr<IWICBitmapFlipRotator> rotator;
        if (SUCCEEDED(factory->CreateBitmapFromSource(picture.Get(), WICBitmapCacheOnLoad, &copy))
            && SUCCEEDED(factory->CreateBitmapFlipRotator(&rotator)) && SUCCEEDED(rotator->Initialize(copy.Get(), turn)))
            picture = rotator;
    }
    picture->GetSize(&width, &height);
    image.width = width;
    image.height = height;
    if (!device_)
        return true;
    std::vector<uint8_t> pixels(size_t(width) * height * 4);
    if (FAILED(picture->CopyPixels(nullptr, width * 4, UINT(pixels.size()), pixels.data())))
        return false;

    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = width;
    desc.Height = height;
    desc.ArraySize = 1;
    desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
    desc.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;
    // A large picture takes a while to copy. This way, no other UI has to wait for that.
    D3D11_TEXTURE2D_DESC flat = desc;
    flat.MipLevels = 1;
    flat.Usage = D3D11_USAGE_IMMUTABLE;
    flat.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    flat.MiscFlags = 0;
    const D3D11_SUBRESOURCE_DATA data{ pixels.data(), width * 4, 0 };
    ComPtr<ID3D11Texture2D> texture, largest;
    if (FAILED(device_->device->CreateTexture2D(&flat, &data, &largest))
        || FAILED(device_->device->CreateTexture2D(&desc, nullptr, &texture))
        || FAILED(device_->device->CreateShaderResourceView(texture.Get(), nullptr, &image.view)))
        return true;        // the device is lost, or out of memory
    const auto turn = device_->turn();
    device_->context->CopySubresourceRegion(texture.Get(), 0, 0, 0, 0, largest.Get(), 0, nullptr);
    device_->context->GenerateMips(image.view.Get());
    return true;
}

uint64_t Images::bytes() const {
    uint64_t sum = 0;
    for (const Image& image : images_)
        sum += image.view ? uint64_t(image.width) * image.height * 4 * 4 / 3 : 0;
    return sum;
}

}  // namespace dia
