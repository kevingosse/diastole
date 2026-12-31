#pragma once
#include "area.h"
#include "atlas.h"
#include "images.h"
#include "pool.h"
#include <vector>

namespace dia {

// Draws dia_frame, for all UIs on a device. Everything that isn't a layer or a filter goes through one shader, as
// instanced quads.
class Renderer {
public:
    explicit Renderer(const Device& device);
    bool ready() const { return ready_; }

    // What has to be drawn again after a change: filters spread it further.
    Area repaint_area(const dia_frame& frame, Area changed);

    // Draws the part of the frame inside area, over whatever the texture holds there.
    bool draw(const dia_frame& frame, ID3D11Texture2D* texture, ID3D11RenderTargetView* view, Area area,
              Atlas& atlas, Images& images);

    // After ClearState, everything has to be bound again.
    void forget_bindings() { bound_ = {}; }
    // Lets go of all textures and buffers, so that they can be freed.
    void unbind();
    // Gives back all memory that the next frame can make again.
    void trim();
    uint64_t layer_bytes() const { return pool_.bytes(); }
    uint32_t draw_calls() const { return draw_calls_; }     // of the last frame

private:
    static constexpr uint32_t MAX_TAPS = 14;

    // An array of dia_frame on the GPU, written anew for every frame.
    struct Array {
        ComPtr<ID3D11Buffer> buffer;
        ComPtr<ID3D11ShaderResourceView> view;
        uint32_t capacity = 0;
    };
    struct Target {
        ID3D11Texture2D* texture;
        ID3D11RenderTargetView* view;
        Area shown;                 // the device pixels it holds, from its first texel on
        Area area;                  // the part that is drawn
    };
    struct Picture {
        TexturePool::Texture* store = nullptr;
        Area area;                  // the device pixels it shows, from its first texel on
        float scale = 1;            // texels per device pixel
        float width() const { return area.width() * scale; }
        float height() const { return area.height() * scale; }
    };
    // As in layer.hlsl
    struct PassConstants {
        struct Sampling { float origin[2], scale[2], size[2], texel[2]; };
        float quad[4];
        Sampling source, second;
        float opacity;
        uint32_t clip, mode, mirrored;
        float step[2];
        uint32_t tap_count, pad;
        float taps[MAX_TAPS][2];
        float matrix_rows[4][4], matrix_offsets[4];
    };
    static PassConstants::Sampling sampling(const Picture& picture, const Picture* to = nullptr, float dx = 0, float dy = 0);
    struct ImageUse { uint32_t instance, image; };
    enum class Pipeline { NONE, FRAME, FRAME_MULTIPLY, PASS, LINES };
    enum Pass { COPY, COMPOSITE, BLEND, SHEET, SHEET_BLEND, BLUR, COLOR_MATRIX, DROP_SHADOW, PASS_COUNT };
    enum class Beyond { NOTHING, MIRROR_IMAGE };    // what a filter sees beyond the edges of a picture

    void create_shaders();
    void create_states();
    void bind_fixed();
    void* map(Array& array, size_t count, uint32_t stride);
    template <typename T> bool upload(Array& array, const T* items, size_t count);
    bool upload_instances(const dia_frame& frame);
    bool make_index_buffer(uint32_t capacity);

    bool draw_lines(Atlas& atlas);
    void match_layers(const dia_frame& frame);
    const dia_filter* sheet_from(const dia_frame& frame, size_t cmd) const;
    void open(const Target& target);
    void use(Pipeline pipeline);
    void set_blend(ID3D11BlendState* blend);
    void set_source(ID3D11ShaderResourceView* source, ID3D11ShaderResourceView* second = nullptr);
    void draw_instances(uint32_t first, uint32_t end, uint32_t blend, Images& images);
    bool push_layer(const dia_frame& frame, const dia_cmd& push, const dia_cmd& pop);
    void pop_layer(const dia_frame& frame, const dia_cmd& cmd);
    void clear(const float (&color)[4]);
    void draw_backdrop(const dia_frame& frame, const dia_cmd& cmd);

    bool copy(const Target& from, Area area, Picture& out);
    bool make_picture(Area area, float scale, Picture& out);
    bool run_filters(const dia_frame& frame, const dia_cmd& cmd, Beyond beyond, Picture& picture);
    bool blur(const Picture& from, float sigma, Beyond beyond, Picture& out);
    void run_pass(Pass shader, const Picture& from, const Picture& to, PassConstants& pass, const Picture* second = nullptr);
    void composite(const Picture& picture, Beyond beyond, Area quad, const dia_cmd& cmd, const dia_filter* sheet = nullptr);
    void draw_quad(Pass shader, const PassConstants& pass);

    const Device& device_;
    ID3D11DeviceContext1* context_;
    bool ready_ = true;

    ComPtr<ID3D11VertexShader> frame_vertices_, pass_vertices_;
    ComPtr<ID3D11PixelShader> frame_pixels_;
    // Made when they are first needed. The first time ever, a driver can take a tenth of a second for a large shader.
    ComPtr<ID3D11PixelShader> multiply_pixels_, pass_pixels_[PASS_COUNT], piece_pixels_;
    ComPtr<ID3D11VertexShader> piece_vertices_;
    ComPtr<ID3D11InputLayout> input_layout_;
    ComPtr<ID3D11RasterizerState> rasterizer_;
    ComPtr<ID3D11SamplerState> linear_clamp_;
    ComPtr<ID3D11BlendState> normal_, multiply_, screen_, plus_lighter_, dest_in_, dest_out_, xor_, source_out_, replace_, larger_;
    ComPtr<ID3D11Buffer> target_constants_, pass_constants_;
    ComPtr<ID3D11ShaderResourceView> contrast_;

    Array instances_, transforms_, clips_, paints_, stops_, points_, pieces_;
    ComPtr<ID3D11Buffer> indices_;
    uint32_t index_capacity_ = 0;
    TexturePool pool_;

    // The frame being drawn. Vectors keep their memory from frame to frame.
    std::vector<ImageUse> image_uses_;      // sorted by instance
    std::vector<D3D11_RECT> line_areas_;    // in the atlas
    std::vector<uint32_t> partners_;        // for each PUSH the number of its POP, and the other way round
    std::vector<uint32_t> open_pushes_;
    struct Layer { Target target; Picture picture; size_t textures_before; };
    std::vector<Layer> layers_;
    Target output_{};                       // the window, or the texture off screen
    float coverage_texel_[2]{}, color_texel_[2]{};
    uint32_t draw_calls_ = 0;

    // What the context currently has, to skip calls that change nothing.
    struct Bound {
        bool fixed = false;
        Pipeline pipeline = Pipeline::NONE;
        ID3D11BlendState* blend = nullptr;
        ID3D11ShaderResourceView* source = nullptr;
        ID3D11ShaderResourceView* second = nullptr;
    } bound_;

    const Target& target() const { return layers_.empty() ? output_ : layers_.back().target; }
};

}  // namespace dia
