#include "png.h"
#include <windows.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <fstream>

namespace test {
namespace {

using Microsoft::WRL::ComPtr;

IWICImagingFactory* factory() {
    static const ComPtr<IWICImagingFactory> made = [] {
        ComPtr<IWICImagingFactory> result;
        CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&result));
        return result;
    }();
    return made.Get();
}

}  // namespace

Bitmap make_bitmap(uint32_t width, uint32_t height) {
    return { width, height, std::vector<uint8_t>(size_t(width) * height * 4) };
}

Bitmap read_png(const std::filesystem::path& path) {
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICBitmapFrameDecode> frame;
    ComPtr<IWICBitmapSource> pixels;
    UINT width = 0, height = 0;
    if (FAILED(factory()->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &decoder))
        || FAILED(decoder->GetFrame(0, &frame)) || FAILED(frame->GetSize(&width, &height))
        || FAILED(WICConvertBitmapSource(GUID_WICPixelFormat32bppRGBA, frame.Get(), &pixels)))
        return {};
    Bitmap bitmap = make_bitmap(width, height);
    return SUCCEEDED(pixels->CopyPixels(nullptr, width * 4, UINT(bitmap.rgba.size()), bitmap.rgba.data())) ? bitmap : Bitmap{};
}

std::vector<uint8_t> encode_png(const Bitmap& bitmap) {
    ComPtr<IStream> stream;
    ComPtr<IWICBitmapEncoder> encoder;
    ComPtr<IWICBitmapFrameEncode> frame;
    ComPtr<IWICBitmap> source;
    if (FAILED(CreateStreamOnHGlobal(nullptr, TRUE, &stream))
        || FAILED(factory()->CreateBitmapFromMemory(bitmap.width, bitmap.height, GUID_WICPixelFormat32bppRGBA, bitmap.width * 4,
                                                    UINT(bitmap.rgba.size()), const_cast<BYTE*>(bitmap.rgba.data()), &source))
        || FAILED(factory()->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder))
        || FAILED(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache)) || FAILED(encoder->CreateNewFrame(&frame, nullptr))
        || FAILED(frame->Initialize(nullptr)) || FAILED(frame->WriteSource(source.Get(), nullptr)) || FAILED(frame->Commit())
        || FAILED(encoder->Commit()))
        return {};
    STATSTG info;
    HGLOBAL memory;
    if (FAILED(stream->Stat(&info, STATFLAG_NONAME)) || FAILED(GetHGlobalFromStream(stream.Get(), &memory)))
        return {};
    const auto* bytes = static_cast<const uint8_t*>(GlobalLock(memory));
    std::vector<uint8_t> result(bytes, bytes + info.cbSize.QuadPart);
    GlobalUnlock(memory);
    return result;
}

bool write_png(const std::filesystem::path& path, const Bitmap& bitmap) {
    const std::vector<uint8_t> bytes = encode_png(bitmap);
    std::ofstream file(path, std::ios::binary);
    file.write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
    return !bytes.empty() && file.good();
}

}  // namespace test
