#include "renderer.h"
#include "contrast.h"
#include "sheet.h"
#include "frame_vs_main.h"
#include "frame_ps_main.h"
#include "frame_ps_multiply.h"
#include "piece_vs_piece.h"
#include "piece_ps_piece.h"
#include "layer_vs_pass.h"
#include "layer_ps_copy.h"
#include "layer_ps_composite.h"
#include "layer_ps_blend.h"
#include "layer_ps_sheet.h"
#include "layer_ps_sheet_blend.h"
#include "layer_ps_blur.h"
#include "layer_ps_color_matrix.h"
#include "layer_ps_drop_shadow.h"
#include <cstring>
#include <span>

namespace dia {
namespace {

// Texture and buffer slots, as in the shaders
constexpr UINT ARRAY_SLOT = 0, COVERAGE_SLOT = 6, COLOR_SLOT = 7, CONTRAST_SLOT = 8, SOURCE_SLOT = 9, PIECE_SLOT = 9;

constexpr uint32_t NO_PARTNER = UINT32_MAX;

struct TargetConstants {
    float origin[2], scale[2];
    float coverage_texel[2], color_texel[2];
};

std::span<const dia_cmd> commands(const dia_frame& frame) { return { frame.cmds, frame.cmd_count }; }

struct Filters {
    std::span<const dia_filter> flat;
    const dia_filter* sheet = nullptr;          // the last one, if it's a DIA_SHEET
};

Filters filters_of(const dia_frame& frame, const dia_cmd& cmd) {
    const size_t first = std::min<size_t>(cmd.first, frame.filter_count);
    const std::span all{ frame.filters + first, std::min<size_t>(cmd.count, frame.filter_count - first) };
    if (cmd.op == DIA_POP && !all.empty() && all.back().kind == DIA_SHEET)
        return { all.first(all.size() - 1), &all.back() };
    return { all };
}

// Skia's limit. More than this looks the same.
constexpr float MAX_SIGMA = 532;

float usable_sigma(float sigma) { return sigma > 0.03f ? std::min(sigma, MAX_SIGMA) : 0; }

// Large blurs run on a smaller copy. This many pixels, across and down, become one of its texels.
int32_t blur_block(float sigma) {
    constexpr float MAX_LOW_SIGMA = 4;
    int32_t block = 1;
    while (sigma > MAX_LOW_SIGMA * float(block))
        block *= 2;
    return block;
}

int32_t shadow_reach(const dia_filter& filter) {
    constexpr float MAX_OFFSET = 8192;
    const float offset = std::max(std::abs(filter.dx), std::abs(filter.dy));
    return int32_t(std::ceil(3 * usable_sigma(filter.sigma)) + std::ceil(std::min(offset, MAX_OFFSET)));
}

// How far the filters of a layer spread its colours, in device pixels.
int32_t filter_reach(const dia_frame& frame, const dia_cmd& cmd) {
    constexpr int32_t MAX_REACH = 16384;
    int32_t reach = 0;
    for (const dia_filter& filter : filters_of(frame, cmd).flat) {
        if (filter.kind == DIA_BLUR)
            reach += int32_t(std::ceil(3 * usable_sigma(filter.sigma)));
        else if (filter.kind == DIA_DROP_SHADOW)
            reach += shadow_reach(filter);
        reach = std::min(reach, MAX_REACH);
    }
    return reach;
}

// A Gaussian in pairs of neighbouring texels: weight, and the distance at which one linear sample reads both.
template <size_t MAX_TAPS> uint32_t gaussian_taps(float sigma, float (&taps)[MAX_TAPS][2]) {
    const int radius = std::min(int(std::ceil(3 * sigma)), int(2 * (MAX_TAPS - 1)));
    auto weight = [&](int i) { return i <= radius ? std::exp(-0.5f * i * i / (sigma * sigma)) : 0; };
    float sum = weight(0);
    for (int i = 1; i <= radius; i++)
        sum += 2 * weight(i);
    taps[0][0] = weight(0) / sum;
    taps[0][1] = 0;
    uint32_t count = 1;
    for (int i = 1; i <= radius; i += 2, count++) {
        const float pair = weight(i) + weight(i + 1);
        taps[count][0] = pair / sum;
        taps[count][1] = i + weight(i + 1) / pair;
    }
    return count;
}

}  // namespace

// ---------------------------------------------------------------------------------------------- setup

Renderer::Renderer(const Device& device) : device_(device), context_(device.context.Get()) {
    create_shaders();
    create_states();
}

void Renderer::create_shaders() {
    ID3D11Device* device = device_.device.Get();
    auto check = [&](HRESULT result) { ready_ = ready_ && SUCCEEDED(result); };
    check(device->CreateVertexShader(frame_vs_main, sizeof frame_vs_main, nullptr, &frame_vertices_));
    check(device->CreateVertexShader(layer_vs_pass, sizeof layer_vs_pass, nullptr, &pass_vertices_));
    check(device->CreatePixelShader(frame_ps_main, sizeof frame_ps_main, nullptr, &frame_pixels_));

    const D3D11_INPUT_ELEMENT_DESC index{ "INDEX", 0, DXGI_FORMAT_R32_UINT, 0, 0, D3D11_INPUT_PER_INSTANCE_DATA, 1 };
    check(device->CreateInputLayout(&index, 1, frame_vs_main, sizeof frame_vs_main, &input_layout_));
}

void Renderer::create_states() {
    ID3D11Device* device = device_.device.Get();
    auto check = [&](HRESULT result) { ready_ = ready_ && SUCCEEDED(result); };

    D3D11_RASTERIZER_DESC rasterizer{};
    rasterizer.FillMode = D3D11_FILL_SOLID;
    rasterizer.CullMode = D3D11_CULL_NONE;      // transforms can mirror
    rasterizer.DepthClipEnable = TRUE;
    rasterizer.ScissorEnable = TRUE;
    check(device->CreateRasterizerState(&rasterizer, &rasterizer_));

    D3D11_SAMPLER_DESC sampler{};
    sampler.Filter = D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT;
    sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    sampler.MaxLOD = D3D11_FLOAT32_MAX;
    check(device->CreateSamplerState(&sampler, &linear_clamp_));

    // Colours are premultiplied
    auto blend = [&](D3D11_BLEND source, D3D11_BLEND below, D3D11_BLEND source_alpha, D3D11_BLEND below_alpha,
                     ComPtr<ID3D11BlendState>& state, D3D11_BLEND_OP how = D3D11_BLEND_OP_ADD) {
        D3D11_BLEND_DESC desc{};
        desc.RenderTarget[0] = { TRUE, source, below, how, source_alpha, below_alpha, how, D3D11_COLOR_WRITE_ENABLE_ALL };
        check(device->CreateBlendState(&desc, &state));
    };
    constexpr D3D11_BLEND ONE = D3D11_BLEND_ONE, ZERO = D3D11_BLEND_ZERO, ALPHA = D3D11_BLEND_SRC_ALPHA,
                          REST = D3D11_BLEND_INV_SRC_ALPHA;
    blend(ONE, REST, ONE, REST, normal_);
    blend(D3D11_BLEND_INV_DEST_ALPHA, D3D11_BLEND_SRC1_COLOR, ONE, REST, multiply_);
    blend(ONE, D3D11_BLEND_INV_SRC_COLOR, ONE, REST, screen_);
    blend(ONE, ONE, ONE, ONE, plus_lighter_);
    blend(ZERO, ALPHA, ZERO, ALPHA, dest_in_);
    blend(ZERO, REST, ZERO, REST, dest_out_);
    blend(D3D11_BLEND_INV_DEST_ALPHA, REST, D3D11_BLEND_INV_DEST_ALPHA, REST, xor_);
    blend(D3D11_BLEND_INV_DEST_ALPHA, ZERO, D3D11_BLEND_INV_DEST_ALPHA, ZERO, source_out_);
    blend(ONE, ZERO, ONE, ZERO, replace_);
    blend(ONE, ONE, ONE, ONE, larger_, D3D11_BLEND_OP_MAX);

    auto constants = [&](UINT size, ComPtr<ID3D11Buffer>& buffer) {
        const D3D11_BUFFER_DESC desc{ size, D3D11_USAGE_DYNAMIC, D3D11_BIND_CONSTANT_BUFFER, D3D11_CPU_ACCESS_WRITE, 0, 0 };
        check(device->CreateBuffer(&desc, nullptr, &buffer));
    };
    constants(sizeof(TargetConstants), target_constants_);
    constants(sizeof(PassConstants), pass_constants_);

    const auto table = text_contrast();
    const D3D11_TEXTURE2D_DESC desc{ 256, CONTRAST_ROWS, 1, 1, DXGI_FORMAT_R8_UNORM, { 1, 0 }, D3D11_USAGE_IMMUTABLE,
                                     D3D11_BIND_SHADER_RESOURCE, 0, 0 };
    const D3D11_SUBRESOURCE_DATA data{ table.data(), 256, 0 };
    ComPtr<ID3D11Texture2D> texture;
    check(device->CreateTexture2D(&desc, &data, &texture));
    if (texture)
        check(device->CreateShaderResourceView(texture.Get(), nullptr, &contrast_));
}

void Renderer::trim() {
    pool_.clear();
    for (Array* array : { &instances_, &transforms_, &clips_, &paints_, &stops_, &points_, &pieces_ })
        *array = {};
    indices_ = nullptr;
    index_capacity_ = 0;
    unbind();
}

void Renderer::unbind() {
    context_->ClearState();
    forget_bindings();
}

// ---------------------------------------------------------------------------------------------- uploading

void* Renderer::map(Array& array, size_t count, uint32_t stride) {
    if (count > UINT32_MAX / 2 / stride)
        return nullptr;
    if (count > array.capacity) {
        array = {};
        const uint32_t capacity = std::max<uint32_t>(uint32_t(count) + uint32_t(count) / 2, 64);
        const D3D11_BUFFER_DESC desc{ capacity * stride, D3D11_USAGE_DYNAMIC, D3D11_BIND_SHADER_RESOURCE,
                                      D3D11_CPU_ACCESS_WRITE, D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, stride };
        if (FAILED(device_.device->CreateBuffer(&desc, nullptr, &array.buffer))
            || FAILED(device_.device->CreateShaderResourceView(array.buffer.Get(), nullptr, &array.view)))
            return nullptr;
        array.capacity = capacity;
        bound_.fixed = false;
    }
    D3D11_MAPPED_SUBRESOURCE mapped;
    return SUCCEEDED(context_->Map(array.buffer.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped)) ? mapped.pData : nullptr;
}

template <typename T> bool Renderer::upload(Array& array, const T* items, size_t count) {
    if (count == 0)
        return true;
    void* memory = map(array, count, sizeof(T));
    if (!memory)
        return false;
    std::memcpy(memory, items, count * sizeof(T));
    context_->Unmap(array.buffer.Get(), 0);
    return true;
}

// Also notes which instances are images. They are looked at right after they were copied, while they are in the cache.
bool Renderer::upload_instances(const dia_frame& frame) {
    image_uses_.clear();
    if (frame.inst_count == 0)
        return true;
    auto* memory = static_cast<dia_inst*>(map(instances_, frame.inst_count, sizeof(dia_inst)));
    if (!memory)
        return false;
    constexpr size_t BLOCK = 64;
    for (size_t first = 0; first < frame.inst_count; first += BLOCK) {
        const size_t end = std::min(first + BLOCK, frame.inst_count);
        std::memcpy(memory + first, frame.insts + first, (end - first) * sizeof(dia_inst));
        for (size_t i = first; i < end; i++) {
            if ((frame.insts[i].kind & 0xff) == DIA_IMAGE)
                image_uses_.push_back({ uint32_t(i), uint32_t(std::clamp(frame.insts[i].b[0], 0.0f, 16777216.0f)) });
        }
    }
    context_->Unmap(instances_.buffer.Get(), 0);
    return instances_.capacity <= index_capacity_ || make_index_buffer(instances_.capacity);
}

// 0, 1, 2, ... for each instance. SV_InstanceID doesn't know where a draw call starts.
bool Renderer::make_index_buffer(uint32_t capacity) {
    std::vector<uint32_t> numbers(capacity);
    for (uint32_t i = 0; i < capacity; i++)
        numbers[i] = i;
    const D3D11_BUFFER_DESC desc{ capacity * 4, D3D11_USAGE_IMMUTABLE, D3D11_BIND_VERTEX_BUFFER, 0, 0, 0 };
    const D3D11_SUBRESOURCE_DATA data{ numbers.data(), 0, 0 };
    if (FAILED(device_.device->CreateBuffer(&desc, &data, &indices_)))
        return false;
    index_capacity_ = capacity;
    bound_.fixed = false;
    return true;
}

// ---------------------------------------------------------------------------------------------- state

void Renderer::bind_fixed() {
    ID3D11Buffer* index_buffer = indices_.Get();
    const UINT stride = 4, offset = 0;
    context_->IASetInputLayout(input_layout_.Get());
    context_->IASetVertexBuffers(0, 1, &index_buffer, &stride, &offset);
    context_->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
    context_->RSSetState(rasterizer_.Get());
    ID3D11Buffer* constants[] = { target_constants_.Get(), pass_constants_.Get() };
    context_->VSSetConstantBuffers(0, 2, constants);
    context_->PSSetConstantBuffers(0, 2, constants);
    context_->PSSetSamplers(0, 1, linear_clamp_.GetAddressOf());
    ID3D11ShaderResourceView* arrays[] = { instances_.view.Get(), transforms_.view.Get(), clips_.view.Get(),
                                           paints_.view.Get(), stops_.view.Get(), points_.view.Get() };
    context_->VSSetShaderResources(ARRAY_SLOT, 5, arrays);
    context_->PSSetShaderResources(ARRAY_SLOT, 6, arrays);
    context_->PSSetShaderResources(CONTRAST_SLOT, 1, contrast_.GetAddressOf());
    bound_.fixed = true;
}

void Renderer::use(Pipeline pipeline) {
    if (pipeline == bound_.pipeline)
        return;
    const bool frame_before = bound_.pipeline == Pipeline::FRAME || bound_.pipeline == Pipeline::FRAME_MULTIPLY;
    if (pipeline == Pipeline::PASS)
        context_->VSSetShader(pass_vertices_.Get(), nullptr, 0);
    else if (pipeline == Pipeline::LINES)
        context_->VSSetShader(piece_vertices_.Get(), nullptr, 0);
    else if (!frame_before)
        context_->VSSetShader(frame_vertices_.Get(), nullptr, 0);
    if (pipeline == Pipeline::LINES)
        context_->PSSetShader(piece_pixels_.Get(), nullptr, 0);
    if (pipeline == Pipeline::FRAME)
        context_->PSSetShader(frame_pixels_.Get(), nullptr, 0);
    if (pipeline == Pipeline::FRAME_MULTIPLY) {
        if (!multiply_pixels_)
            device_.device->CreatePixelShader(frame_ps_multiply, sizeof frame_ps_multiply, nullptr, &multiply_pixels_);
        context_->PSSetShader(multiply_pixels_.Get(), nullptr, 0);
    }
    bound_.pipeline = pipeline;
}

void Renderer::set_blend(ID3D11BlendState* blend) {
    if (blend != bound_.blend)
        context_->OMSetBlendState(blend, nullptr, 0xffffffff);
    bound_.blend = blend;
}

void Renderer::set_source(ID3D11ShaderResourceView* source, ID3D11ShaderResourceView* second) {
    if (source == bound_.source && second == bound_.second)
        return;
    ID3D11ShaderResourceView* views[] = { source, second };
    context_->PSSetShaderResources(SOURCE_SLOT, 2, views);
    bound_.source = source;
    bound_.second = second;
}

// Sends drawing to a target. A texture can't be read and drawn to at the same time, so sources are taken off first.
void Renderer::open(const Target& target) {
    set_source(nullptr);
    context_->OMSetRenderTargets(1, &target.view, nullptr);
    const float width = float(target.shown.width()), height = float(target.shown.height());
    const D3D11_VIEWPORT viewport{ 0, 0, width, height, 0, 1 };
    context_->RSSetViewports(1, &viewport);
    const D3D11_RECT scissor{ target.area.left - target.shown.left, target.area.top - target.shown.top,
                              target.area.right - target.shown.left, target.area.bottom - target.shown.top };
    context_->RSSetScissorRects(1, &scissor);

    TargetConstants constants{ { float(target.shown.left), float(target.shown.top) }, { 2 / width, 2 / height },
                               { coverage_texel_[0], coverage_texel_[1] }, { color_texel_[0], color_texel_[1] } };
    D3D11_MAPPED_SUBRESOURCE mapped;
    if (SUCCEEDED(context_->Map(target_constants_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
        std::memcpy(mapped.pData, &constants, sizeof constants);
        context_->Unmap(target_constants_.Get(), 0);
    }
}

// Fills the part of the current target that is drawn. The colour is premultiplied.
void Renderer::clear(const float (&color)[4]) {
    const Target& to = target();
    const D3D11_RECT rect{ to.area.left - to.shown.left, to.area.top - to.shown.top,
                           to.area.right - to.shown.left, to.area.bottom - to.shown.top };
    context_->ClearView(to.view, color, &rect, 1);
}

// ---------------------------------------------------------------------------------------------- the frame

// The DIA_SHEET of the layer that starts with this command, or null.
const dia_filter* Renderer::sheet_from(const dia_frame& frame, size_t cmd) const {
    const bool starts_layer = frame.cmds[cmd].op == DIA_PUSH && partners_[cmd] != NO_PARTNER;
    return starts_layer ? filters_of(frame, frame.cmds[partners_[cmd]]).sheet : nullptr;
}

Area Renderer::repaint_area(const dia_frame& frame, Area changed) {
    match_layers(frame);
    for (size_t i = 0; i < frame.cmd_count; i++) {
        const dia_cmd& cmd = frame.cmds[i];
        if (const dia_filter* filter = sheet_from(frame, i)) {
            // The commands in it have the coordinates of the sheet. If a filter spreads what changed there, all of it is
            // drawn again. Otherwise, a change only reaches the next pixel on the sheet.
            const dia_cmd& pop = frame.cmds[partners_[i]];
            const bool spreads = !filters_of(frame, pop).flat.empty() || std::any_of(&cmd, &pop, [](const dia_cmd& inside) {
                return inside.op == DIA_BACKDROP || (inside.op == DIA_POP && inside.count > 0);
            });
            const Sheet sheet(*filter);
            const Area seen = sheet.on_screen(grow(cover(cmd.bounds), filter_reach(frame, pop) + 1));
            const Area inside = intersect(changed, seen);
            if (!inside.empty())
                changed = unite(changed, spreads ? seen : intersect(seen, grow(inside, sheet.magnification(inside))));
            i = partners_[i];
        } else if (cmd.op == DIA_POP && cmd.count > 0 && partners_[i] != NO_PARTNER) {
            const Area inside = intersect(changed, cover(frame.cmds[partners_[i]].bounds));
            changed = unite(changed, grow(inside, filter_reach(frame, cmd)));
        } else if (cmd.op == DIA_BACKDROP && !intersect(changed, cover(cmd.bounds)).empty()) {
            changed = unite(changed, cover(cmd.bounds));
        }
    }
    // A backdrop filter reads all of its area from the screen, so either all of it is drawn again or nothing.
    Area before;
    do {
        before = changed;
        for (size_t i = 0; i < frame.cmd_count; i++) {
            const dia_cmd& cmd = frame.cmds[i];
            if (sheet_from(frame, i))
                i = partners_[i];
            else if (cmd.op == DIA_BACKDROP && !intersect(changed, cover(cmd.bounds)).empty())
                changed = unite(changed, cover(cmd.bounds));
        }
    } while (changed != before);
    return changed;
}

bool Renderer::draw(const dia_frame& frame, ID3D11Texture2D* texture, ID3D11RenderTargetView* view, Area area,
                    Atlas& atlas, Images& images) {
    draw_calls_ = 0;
    D3D11_TEXTURE2D_DESC desc;
    texture->GetDesc(&desc);
    output_ = { texture, view, { 0, 0, int32_t(desc.Width), int32_t(desc.Height) }, area };

    if (!upload_instances(frame) || !upload(transforms_, frame.xforms, frame.xform_count)
        || !upload(clips_, frame.clips, frame.clip_count) || !upload(paints_, frame.paints, frame.paint_count)
        || !upload(stops_, frame.stops, frame.stop_count)
        || !upload(points_, reinterpret_cast<const float(*)[2]>(frame.points), frame.point_count))
        return false;
    if (!draw_lines(atlas))
        return false;
    if (!bound_.fixed)
        bind_fixed();
    atlas.texel_size(Atlas::COVERAGE, coverage_texel_);
    atlas.texel_size(Atlas::COLOR, color_texel_);
    open(output_);
    ID3D11ShaderResourceView* pages[] = { atlas.view(Atlas::COVERAGE), atlas.view(Atlas::COLOR) };
    context_->PSSetShaderResources(COVERAGE_SLOT, 2, pages);

    const float alpha = frame.clear[3];
    clear({ frame.clear[0] * alpha, frame.clear[1] * alpha, frame.clear[2] * alpha, alpha });

    match_layers(frame);
    const std::span<const dia_cmd> cmds = commands(frame);
    for (size_t i = 0; i < cmds.size(); i++) {
        const dia_cmd& cmd = cmds[i];
        switch (cmd.op) {
            case DIA_DRAW: {
                const size_t first = std::min<size_t>(cmd.first, frame.inst_count);
                const size_t end = first + std::min<size_t>(cmd.count, frame.inst_count - first);
                draw_instances(uint32_t(first), uint32_t(end), cmd.blend, images);
                break;
            }
            case DIA_PUSH: {
                const uint32_t pop = partners_[i];
                if (pop == NO_PARTNER) {
                    i = cmds.size();                    // a broken frame: what follows would never be shown
                } else if (!push_layer(frame, cmd, cmds[pop])) {
                    i = pop;                            // nothing of it can be seen
                    if (cmds[pop].blend == DIA_DEST_IN)
                        clear({ 0, 0, 0, 0 });          // so nothing of what it masks either
                }
                break;
            }
            case DIA_POP:
                if (!layers_.empty())
                    pop_layer(frame, cmd);
                break;
            case DIA_BACKDROP:
                draw_backdrop(frame, cmd);
                break;
        }
    }
    layers_.clear();
    set_source(nullptr);
    pool_.end_frame();
    return true;
}

// Draws the lines that are new in the atlas. The pieces of a line overlap, so the larger coverage counts.
bool Renderer::draw_lines(Atlas& atlas) {
    if (atlas.lines().empty())
        return true;
    const std::span<const dia_piece> pieces = atlas.pieces();
    if (!upload(pieces_, pieces.data(), pieces.size()) || (pieces_.capacity > index_capacity_ && !make_index_buffer(pieces_.capacity)))
        return false;
    if (!piece_vertices_) {
        ID3D11Device* device = device_.device.Get();
        if (FAILED(device->CreateVertexShader(piece_vs_piece, sizeof piece_vs_piece, nullptr, &piece_vertices_))
            || FAILED(device->CreatePixelShader(piece_ps_piece, sizeof piece_ps_piece, nullptr, &piece_pixels_)))
            return false;
    }
    if (!bound_.fixed)
        bind_fixed();
    // The atlas can't be read while it's drawn to.
    ID3D11ShaderResourceView* const nothing = nullptr;
    context_->PSSetShaderResources(COVERAGE_SLOT, 1, &nothing);
    const Area all{ 0, 0, int32_t(atlas.width()), int32_t(atlas.height()) };
    open({ nullptr, atlas.target(), all, all });
    line_areas_.clear();
    for (const Atlas::Line& line : atlas.lines())
        line_areas_.push_back(line.area);
    constexpr float NOTHING[4]{};
    context_->ClearView(atlas.target(), NOTHING, line_areas_.data(), UINT(line_areas_.size()));
    use(Pipeline::LINES);
    set_blend(larger_.Get());
    context_->VSSetShaderResources(PIECE_SLOT, 1, pieces_.view.GetAddressOf());
    context_->DrawInstanced(4, UINT(pieces.size()), 0, 0);
    draw_calls_++;
    atlas.forget_lines();
    return true;
}

void Renderer::match_layers(const dia_frame& frame) {
    partners_.assign(frame.cmd_count, NO_PARTNER);
    open_pushes_.clear();
    for (uint32_t i = 0; i < frame.cmd_count; i++) {
        if (frame.cmds[i].op == DIA_PUSH) {
            open_pushes_.push_back(i);
        } else if (frame.cmds[i].op == DIA_POP && !open_pushes_.empty()) {
            partners_[i] = open_pushes_.back();
            partners_[open_pushes_.back()] = i;
            open_pushes_.pop_back();
        }
    }
}

void Renderer::draw_instances(uint32_t first, uint32_t end, uint32_t blend, Images& images) {
    use(blend == DIA_MULTIPLY ? Pipeline::FRAME_MULTIPLY : Pipeline::FRAME);
    set_blend(blend == DIA_MULTIPLY ? multiply_.Get() : blend == DIA_SCREEN ? screen_.Get()
        : blend == DIA_PLUS_LIGHTER ? plus_lighter_.Get() : blend == DIA_DEST_IN ? dest_in_.Get()
        : blend == DIA_DEST_OUT ? dest_out_.Get() : blend == DIA_XOR ? xor_.Get()
        : blend == DIA_SOURCE_OUT ? source_out_.Get() : normal_.Get());
    auto draw = [&](uint32_t to) {
        if (to > first) {
            context_->DrawInstanced(4, to - first, 0, first);
            draw_calls_++;
        }
        first = to;
    };
    // One call, unless images in it need different textures.
    auto image = std::ranges::lower_bound(image_uses_, first, {}, &ImageUse::instance);
    for (; image != image_uses_.end() && image->instance < end; ++image) {
        ID3D11ShaderResourceView* view = images.view(image->image);
        if (view != bound_.source) {
            draw(image->instance);
            set_source(view);
        }
    }
    draw(end);
}

// ---------------------------------------------------------------------------------------------- layers

bool Renderer::push_layer(const dia_frame& frame, const dia_cmd& push, const dia_cmd& pop) {
    const Area bounds = cover(push.bounds);
    const Filters filters = filters_of(frame, pop);
    Area needed = target().area;
    if (filters.sheet) {
        needed = grow(Sheet(*filters.sheet).on_sheet(needed), 2);       // 1 for linear sampling, 1 for rounding
        // A backdrop filter in it reads all of its area, and repaint_area knows nothing about it.
        if (!needed.empty() && std::any_of(&push, &pop, [](const dia_cmd& cmd) { return cmd.op == DIA_BACKDROP; }))
            needed = bounds;
    }
    Area area = intersect(bounds, grow(needed, filter_reach(frame, pop)));
    if (area.empty())
        return false;
    // Which pixels share a texel in the copy for a large blur must not depend on how much of the frame is drawn.
    for (const dia_filter& filter : filters.flat) {
        const int32_t block = blur_block(usable_sigma(filter.sigma));
        area.left = std::min(area.left, bounds.left + (area.left - bounds.left) / block * block);
        area.top = std::min(area.top, bounds.top + (area.top - bounds.top) / block * block);
    }
    if (filters.sheet) {            // the only layers that can be much larger than the window
        constexpr int32_t LARGEST = D3D11_REQ_TEXTURE2D_U_OR_V_DIMENSION, MOST_PIXELS = 1 << 26;
        area.right = std::min(area.right, area.left + LARGEST);
        area.bottom = std::min(area.bottom, area.top + std::min(LARGEST, MOST_PIXELS / area.width()));
    }
    Layer layer{ .textures_before = pool_.taken() };
    if (!make_picture(area, 1, layer.picture))
        return false;
    layer.target = { layer.picture.store->texture.Get(), layer.picture.store->target.Get(), layer.picture.area, layer.picture.area };
    layers_.push_back(layer);
    open(layer.target);
    const float transparent[4] = {};
    context_->ClearRenderTargetView(layer.target.view, transparent);
    return true;
}

void Renderer::pop_layer(const dia_frame& frame, const dia_cmd& cmd) {
    const Layer layer = layers_.back();
    layers_.pop_back();
    Picture picture = layer.picture;
    if (run_filters(frame, cmd, Beyond::NOTHING, picture)) {
        open(target());
        const dia_filter* sheet = filters_of(frame, cmd).sheet;
        const Area seen = sheet ? Sheet(*sheet).on_screen(grow(picture.area, 1)) : picture.area;
        // These also erase what is outside of the layer.
        composite(picture, Beyond::NOTHING, cmd.blend == DIA_DEST_IN || cmd.blend == DIA_SOURCE_OUT ? target().area : intersect(seen, target().area), cmd, sheet);
    } else {
        open(target());
    }
    pool_.give_back(layer.textures_before);
}

void Renderer::draw_backdrop(const dia_frame& frame, const dia_cmd& cmd) {
    const Area area = intersect(cover(cmd.bounds), target().shown), visible = intersect(area, target().area);
    if (visible.empty())
        return;
    const size_t textures_before = pool_.taken();
    Picture picture;
    if (copy(target(), area, picture) && run_filters(frame, cmd, Beyond::MIRROR_IMAGE, picture)) {
        open(target());
        dia_cmd plain = cmd;
        plain.blend = DIA_NORMAL;
        composite(picture, Beyond::MIRROR_IMAGE, visible, plain);
    } else {
        open(target());
    }
    pool_.give_back(textures_before);
}

bool Renderer::make_picture(Area area, float scale, Picture& out) {
    if (area.empty())
        return false;
    out.area = area;
    out.scale = scale;
    out.store = pool_.take(device_, uint32_t(std::ceil(out.width())), uint32_t(std::ceil(out.height())));
    return out.store != nullptr;
}

bool Renderer::copy(const Target& from, Area area, Picture& out) {
    if (!make_picture(area, 1, out))
        return false;
    set_source(nullptr);
    const D3D11_BOX box{ UINT(area.left - from.shown.left), UINT(area.top - from.shown.top), 0,
                         UINT(area.right - from.shown.left), UINT(area.bottom - from.shown.top), 1 };
    context_->CopySubresourceRegion(out.store->texture.Get(), 0, 0, 0, 0, from.texture, 0, &box);
    return true;
}

void Renderer::draw_quad(Pass shader, const PassConstants& pass) {
    constexpr std::span<const BYTE> CODE[PASS_COUNT] = {
        layer_ps_copy, layer_ps_composite, layer_ps_blend, layer_ps_sheet, layer_ps_sheet_blend, layer_ps_blur,
        layer_ps_color_matrix, layer_ps_drop_shadow };
    ComPtr<ID3D11PixelShader>& pixels = pass_pixels_[shader];
    if (!pixels)
        device_.device->CreatePixelShader(CODE[shader].data(), CODE[shader].size(), nullptr, &pixels);
    D3D11_MAPPED_SUBRESOURCE mapped;
    if (FAILED(context_->Map(pass_constants_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped)))
        return;
    std::memcpy(mapped.pData, &pass, sizeof pass);
    context_->Unmap(pass_constants_.Get(), 0);
    use(Pipeline::PASS);
    context_->PSSetShader(pixels.Get(), nullptr, 0);
    context_->Draw(4, 0);
    draw_calls_++;
}

// Blends a picture into the current target. Pictures that a blur has made smaller are enlarged on the way.
void Renderer::composite(const Picture& picture, Beyond beyond, Area quad, const dia_cmd& cmd, const dia_filter* sheet) {
    if (quad.empty())
        return;
    ID3D11BlendState* fixed = cmd.blend == DIA_NORMAL ? normal_.Get() : cmd.blend == DIA_SCREEN ? screen_.Get()
        : cmd.blend == DIA_PLUS_LIGHTER ? plus_lighter_.Get() : cmd.blend == DIA_DEST_IN ? dest_in_.Get()
        : cmd.blend == DIA_DEST_OUT ? dest_out_.Get() : cmd.blend == DIA_XOR ? xor_.Get()
        : cmd.blend == DIA_SOURCE_OUT ? source_out_.Get() : nullptr;
    Picture below{};
    if (!fixed && !copy(target(), quad, below))
        return;

    PassConstants pass{ .quad = { float(quad.left), float(quad.top), float(quad.width()), float(quad.height()) } };
    pass.source = sampling(picture);
    if (below.store)
        pass.second = sampling(below);
    pass.mirrored = beyond == Beyond::MIRROR_IMAGE;
    pass.opacity = std::clamp(cmd.opacity, 0.0f, 1.0f);
    pass.clip = cmd.clip;
    pass.mode = cmd.blend;
    for (int row = 0; sheet && row < 3; row++)
        std::copy_n(&sheet->m[row * 3], 3, pass.matrix_rows[row]);
    set_source(picture.store->view.Get(), below.store ? below.store->view.Get() : nullptr);
    set_blend(fixed ? fixed : normal_.Get());
    draw_quad(sheet ? (fixed ? SHEET : SHEET_BLEND) : fixed ? COMPOSITE : BLEND, pass);
}

// ---------------------------------------------------------------------------------------------- filters

// How a shader that knows positions in the frame finds the texels of a picture. With `to`, positions are texels of
// that picture instead.
Renderer::PassConstants::Sampling Renderer::sampling(const Picture& picture, const Picture* to, float dx, float dy) {
    const float left = picture.area.left + dx, top = picture.area.top + dy;
    PassConstants::Sampling result{ { left, top }, { picture.scale, picture.scale }, { picture.width(), picture.height() },
                                    { 1.0f / picture.store->width, 1.0f / picture.store->height } };
    if (to) {
        result.origin[0] = (left - to->area.left) * to->scale;
        result.origin[1] = (top - to->area.top) * to->scale;
        result.scale[0] = result.scale[1] = picture.scale / to->scale;
    }
    return result;
}

// Fills a picture by running a shader for each of its texels.
void Renderer::run_pass(Pass shader, const Picture& from, const Picture& to, PassConstants& pass, const Picture* second) {
    const Area texels{ 0, 0, int32_t(std::ceil(to.width())), int32_t(std::ceil(to.height())) };
    open({ to.store->texture.Get(), to.store->target.Get(), texels, texels });
    pass.quad[2] = float(texels.width());
    pass.quad[3] = float(texels.height());
    pass.source = sampling(from, &to);
    set_source(from.store->view.Get(), second ? second->store->view.Get() : nullptr);
    set_blend(replace_.Get());
    draw_quad(shader, pass);
}

bool Renderer::blur(const Picture& from, float sigma, Beyond beyond, Picture& out) {
    // Halving a picture blurs it a little by itself, and so does enlarging it in the end: both count towards sigma.
    sigma *= from.scale;
    const int32_t shrink = blur_block(sigma);
    const float factor = float(shrink), own_variance = shrink > 1 ? (factor * factor - 1) / 12 + factor * factor / 6 : 0;
    const float low_sigma = std::sqrt(sigma * sigma - own_variance) / factor;
    const bool mirrored = beyond == Beyond::MIRROR_IMAGE;
    const int32_t padding = mirrored ? 0 : int32_t(std::ceil(3 * low_sigma)) + 1;       // in texels of the smallest copy

    PassConstants pass{};
    pass.mirrored = mirrored;
    Picture low = from;
    for (int32_t halved = 2; halved <= shrink; halved *= 2) {
        const int32_t block = int32_t(std::lround(2 / low.scale));      // device pixels per texel of the next copy
        Area area = low.area;
        if (!mirrored) {
            area.right = area.left + (area.width() + block - 1) / block * block;
            area.bottom = area.top + (area.height() + block - 1) / block * block;
            area = grow(area, halved == shrink ? padding * block : 0);
        }
        Picture half;
        if (!make_picture(area, low.scale / 2, half))
            return false;
        run_pass(COPY, low, half, pass);
        low = half;
    }

    pass.tap_count = gaussian_taps(low_sigma, pass.taps);
    const Area area = shrink > 1 ? low.area : grow(low.area, int32_t(std::lround(padding / low.scale)));
    Picture across;
    if (!make_picture(area, low.scale, across) || !make_picture(area, low.scale, out))
        return false;
    pass.step[0] = 1;
    run_pass(BLUR, low, across, pass);
    pass.step[0] = 0;
    pass.step[1] = 1;
    run_pass(BLUR, across, out, pass);
    return true;
}

bool Renderer::run_filters(const dia_frame& frame, const dia_cmd& cmd, Beyond beyond, Picture& picture) {
    for (const dia_filter& filter : filters_of(frame, cmd).flat) {
        const float sigma = usable_sigma(filter.sigma);
        Picture result;
        PassConstants pass{};
        pass.mirrored = beyond == Beyond::MIRROR_IMAGE;
        if (filter.kind == DIA_BLUR) {
            if (sigma == 0)
                continue;
            if (!blur(picture, sigma, beyond, result))
                return false;
        } else if (filter.kind == DIA_COLOR_MATRIX) {
            if (!make_picture(picture.area, picture.scale, result))
                return false;
            for (int row = 0; row < 4; row++) {
                std::memcpy(pass.matrix_rows[row], &filter.m[row * 5], sizeof pass.matrix_rows[row]);
                pass.matrix_offsets[row] = filter.m[row * 5 + 4];
            }
            run_pass(COLOR_MATRIX, picture, result, pass);
        } else if (filter.kind == DIA_DROP_SHADOW) {
            Picture shadow = picture;
            if (sigma > 0 && !blur(picture, sigma, beyond, shadow))
                return false;
            const int32_t reach = beyond == Beyond::NOTHING ? shadow_reach(filter) : 0;
            const int32_t texel = int32_t(std::lround(1 / picture.scale));
            if (!make_picture(grow(picture.area, (reach + texel - 1) / texel * texel), picture.scale, result))
                return false;
            pass.second = sampling(shadow, &result, filter.dx, filter.dy);
            std::memcpy(pass.matrix_rows[0], filter.m, sizeof pass.matrix_rows[0]);
            run_pass(DROP_SHADOW, picture, result, pass, &shadow);
        } else {
            continue;
        }
        picture = result;
    }
    return true;
}

}  // namespace dia
