#include "../platform.h"
#include "engine_surface.h"

#include <intrin.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <filesystem>
#include <functional>
#include <mutex>
#include <span>
#include <string>
#include <thread>
#include <utility>

#include "engine/host/view.h"
#include "util.h"

namespace dia::win {

namespace {

// Blood builds the engine for what compilers call x86-64-v3. Most processors since 2013 have all of that, but not every cheap
// one. On the others it would crash the app.
bool processor_is_enough() {
  const auto has = [](unsigned leaf, int part, int bits) {
    int parts[4];
    __cpuidex(parts, static_cast<int>(leaf), 0);
    return (parts[part] & bits) == bits;
  };
  return IsProcessorFeaturePresent(PF_AVX2_INSTRUCTIONS_AVAILABLE) &&  // Windows has a say in that, too
         has(1, 2, 1 << 12 | 1 << 22 | 1 << 29) &&                     // FMA, MOVBE, F16C
         has(7, 1, 1 << 3 | 1 << 8) &&                                 // BMI1, BMI2
         has(0x80000001, 2, 1 << 5);                                   // LZCNT
}

// Most apps never need the engine's DLL, so it's loaded late. It has to come from the folder of this one: Windows alone
// would only look next to the app.
std::string load_engine() {
  if (!processor_is_enough()) return "this PC's processor is too old for it, it has no AVX2";
  std::wstring path(32768, L'\0');
  path.resize(GetModuleFileNameW(this_module(), path.data(), static_cast<DWORD>(path.size())));
  const std::filesystem::path file = std::filesystem::path(path).parent_path() / L"diastole_engine.dll";
  if (LoadLibraryExW(file.c_str(), nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS)) return {};
  return "diastole_engine.dll can't be loaded: " + hresult_text(HRESULT_FROM_WIN32(GetLastError()));
}

// Returns what went wrong, or nothing. The picture is opaque.
std::string write_png(const std::filesystem::path& file, const engine::Picture& picture) {
  using Microsoft::WRL::ComPtr;
  std::vector<uint8_t> rgba;
  if (picture.read) rgba = picture.read();
  if (rgba.empty()) return "the picture couldn't be read back from the graphics card";
  const bool owns_com = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
  HRESULT hr = E_FAIL;
  {
    ComPtr<IWICImagingFactory> factory;
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapEncoder> encoder;
    ComPtr<IWICBitmapFrameEncode> frame;
    ComPtr<IWICBitmap> bitmap;
    ComPtr<IWICBitmapSource> pixels;
    const auto ok = [&](HRESULT result) { return SUCCEEDED(hr = result); };
    if (ok(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory))) &&
        ok(factory->CreateBitmapFromMemory(picture.width, picture.height, GUID_WICPixelFormat32bppRGBA, picture.width * 4,
                                           static_cast<UINT>(rgba.size()), rgba.data(), &bitmap)) &&
        ok(WICConvertBitmapSource(GUID_WICPixelFormat24bppBGR, bitmap.Get(), &pixels)) && ok(factory->CreateStream(&stream)) &&
        ok(stream->InitializeFromFilename(file.c_str(), GENERIC_WRITE)) && ok(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder)) &&
        ok(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache)) && ok(encoder->CreateNewFrame(&frame, nullptr)) &&
        ok(frame->Initialize(nullptr)) && ok(frame->WriteSource(pixels.Get(), nullptr)) && ok(frame->Commit()))
      ok(encoder->Commit());
  }
  if (owns_com) CoUninitialize();
  return SUCCEEDED(hr) ? std::string() : "the picture couldn't be written: " + hresult_text(hr);
}

class EngineSurface final : public ViewSurface, engine::View::Client {
 public:
  EngineSurface(Site& site, HWND container, Size size, uint32_t background, std::shared_ptr<const Package> package,
                std::shared_ptr<const Desk> desk, std::vector<float> stream_values, SurfaceClient& client)
      : site_(site), client_(std::make_shared<SurfaceClient*>(&client)), reach_(client_), desk_(std::move(desk)),
        numbers_(std::move(stream_values)) {
    const auto text = [&](std::string_view path) {
      const PackageFile* const file = package->find(path);
      return file ? std::string(file->bytes) : std::string();
    };
    engine::View::Options options;
    options.css = text("engine/ui.css");
    options.script = text("engine/ui.js");
    options.file = [package](std::string_view path) {
      const PackageFile* const file = package->find(path);
      return file ? file->bytes : std::string_view();
    };
    options.parent = container;
    options.width = size.width;
    options.height = size.height;
    options.background = background;
    options.scale = wanted_scale();
    options.out_of_sight = true;
    view_ = std::make_unique<engine::View>(static_cast<engine::View::Client&>(*this), std::move(options));
    site_.surface_added(*this);
    later([](SurfaceClient& c) { c.surface_loading(); });
  }

  ~EngineSurface() override {
    site_.surface_removed(*this);
    client_.reset();
    view_.reset();  // from here on nothing calls back
    if (writer_.joinable()) writer_.join();
  }

  void stop() override {
    client_.reset();
    view_->stop();
  }
  void send(std::string_view json) override { view_->send(std::string(json)); }
  void after_paint(std::function<void()> done) override { view_->after_paint(answer(std::move(done))); }
  void set_awake(bool awake) override { view_->set_awake(awake); }

  void send_streams() override {
    if (numbers_.empty()) return;
    std::vector<engine::StreamPlace> places;
    for (const Desk::Stream& s : desk_->streams())
      places.push_back({s.name, static_cast<uint32_t>(s.offset), static_cast<uint32_t>(s.length)});
    std::lock_guard lock(numbers_mutex_);
    view_->streams(numbers_, places);
    streams_sent_ = true;
  }
  void streams_written(std::span<const float> all) override {
    std::lock_guard lock(numbers_mutex_);
    numbers_.assign(all.begin(), all.end());
    if (streams_sent_) view_->streams(numbers_);
  }

  void capture(const std::string& path, std::function<void(std::string error)> done) override {
    view_->capture([this, file = path_from_utf8(path), done = answer(std::move(done))](engine::Picture picture) {
      // The UI goes on moving while the picture is read and packed. One after the other: they may be for the same file.
      writer_ = std::thread([file, done, picture = std::move(picture), before = std::move(writer_)]() mutable {
        if (before.joinable()) before.join();
        done(write_png(file, picture));
      });
    });
  }
  void measure(double ms, std::function<void(std::vector<double> frames, std::string error)> done) override {
    view_->measure(ms, [done = answer(std::move(done))](std::vector<double> frames) { done(std::move(frames), std::string()); });
  }

  void raise() override { view_->raise(); }
  const char* backend() const override { return "engine"; }
  void resize(Size size) override { view_->resize(size.width, size.height); }
  void focus() override { view_->focus(); }
  bool has_focus() const override { return view_->has_focus(); }
  double scale() const override { return view_->scale(); }

 private:
  // The engine calls from its own threads. Everything is passed on from the message loop, unless this surface is gone by
  // then or has been stopped.
  void later(std::function<void(SurfaceClient&)> call) {
    site_.post([reach = reach_, call = std::move(call)] {
      if (const auto client = reach.lock()) call(**client);
    });
  }
  template <class... Results>
  std::function<void(Results...)> answer(std::function<void(Results...)> done) {
    return [this, reach = reach_, done = std::move(done)](Results... results) {
      site_.post([reach, done, ... results = std::move(results)] {
        if (reach.lock()) done(results...);
      });
    };
  }

  void view_message(std::string json) override {
    later([json = std::move(json)](SurfaceClient& c) { c.surface_message(json); });
  }
  void view_failed(std::string why, bool no_graphics) override {
    later([loss = no_graphics ? Loss::kEngine : Loss::kSurface, why = std::move(why)](SurfaceClient& c) { c.surface_lost(loss, why); });
  }
  void view_rescue_key() override { site_.rescue_key_pressed(); }

  Site& site_;
  std::shared_ptr<SurfaceClient*> client_;            // the message loop's thread only
  const std::weak_ptr<SurfaceClient*> reach_;         // for the others
  const std::shared_ptr<const Desk> desk_;

  std::mutex numbers_mutex_;
  std::vector<float> numbers_;
  bool streams_sent_ = false;

  std::thread writer_;                                // packs a picture
  std::unique_ptr<engine::View> view_;
};

}  // namespace

const std::string& engine_problem() {
  static const std::string problem = load_engine();
  return problem;
}

std::unique_ptr<ViewSurface> make_engine_surface(ViewSurface::Site& site, HWND container, Size size, uint32_t background,
                                                 std::shared_ptr<const Package> package, std::shared_ptr<const Desk> desk,
                                                 std::vector<float> stream_values, SurfaceClient& client) {
  return std::make_unique<EngineSurface>(site, container, size, background, std::move(package), std::move(desk), std::move(stream_values), client);
}

}  // namespace dia::win
