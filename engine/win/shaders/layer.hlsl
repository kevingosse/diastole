// Passes over whole pictures: blending layers back, blur, colour matrix, drop shadow.
#include "common.hlsli"

Texture2D<float4> source : register(t9);
Texture2D<float4> second : register(t10);       // blend: a copy of what is below. Drop shadow: the blurred picture

cbuffer LayerPass : register(b1) {
    float4 quad;                // what to fill: x, y, w, h
    float2 source_origin;       // texel = (position - origin) * scale
    float2 source_scale;
    float2 source_size;         // texels in use; the texture may be larger
    float2 source_texel;        // 1 / size of the texture
    float2 second_origin;
    float2 second_scale;
    float2 second_size;
    float2 second_texel;
    float opacity;
    uint clip;
    uint mode;                  // dia_blend
    uint mirrored;              // what lies beyond the edges of the source: its mirror image, or nothing
    float2 step;                // blur: direction, in texels
    uint tap_count;
    uint pass_pad;
    float4 taps[7];             // blur: pairs of weight, distance
    float4 matrix_rows[4];      // colour matrix. Drop shadow: its colour in the first row. Sheet: the 3 x 3 matrix
    float4 matrix_offsets;
};

static const float MAX_SHEET_SAMPLES = 16;      // across and down

float4 vs_pass(uint vertex : SV_VertexID) : SV_Position {
    return to_clip_space(quad.xy + quad.zw * float2(vertex & 1, vertex >> 1));
}

float4 read_source(float2 texel) {
    float left = 1;
    if (mirrored != 0) {
        // A smaller copy can end in the middle of a texel.
        texel = clamp(source_size - abs(source_size - abs(texel)), 0.5, ceil(source_size) - 0.5);
    } else {
        texel = inside_slot(texel, source_size, left);
    }
    return source.SampleLevel(linear_clamp, texel * source_texel, 0) * left;
}

float4 sample_source(float2 position) {
    return read_source((position - source_origin) * source_scale);
}

float4 sample_second(float2 position) {
    float left;
    float2 texel = inside_slot((position - second_origin) * second_scale, second_size, left);
    return second.SampleLevel(linear_clamp, texel * second_texel, 0) * left;
}

// The source is a flat sheet that is seen at an angle: matrix_rows leads from the screen to the sheet.
float4 sample_sheet(float2 device) {
    float4 sum = 0;
    float3 at = mul(float3x3(matrix_rows[0].xyz, matrix_rows[1].xyz, matrix_rows[2].xyz), float3(device, 1));
    [branch] if (at.z > 0) {        // not behind the viewer
        float2 position = at.xy / at.z, texel = (position - source_origin) * source_scale;
        // How far it is on the sheet to the next pixel on the right and to the one below, in texels.
        float2 right = (float2(matrix_rows[0].x, matrix_rows[1].x) - position * matrix_rows[2].x) / at.z * source_scale;
        float2 down = (float2(matrix_rows[0].y, matrix_rows[1].y) - position * matrix_rows[2].y) / at.z * source_scale;
        float2 reach = (abs(right) + abs(down)) / 2 + 0.5;
        [branch] if (all(texel > -reach) && all(texel < source_size + reach)) {
            // One linear sample is as good as the average over a pixel that covers up to 1.4 texels. Beyond that, fine
            // lines and text would flicker while the sheet turns, so more samples are taken. Their distance gives all of
            // them together the same variance as the pixel. It starts at 0, so nothing jumps where one more is added.
            float2 covered = float2(dot(right, right), dot(down, down));
            float2 count = clamp(ceil(sqrt(max(covered - 1, 0))), 1, MAX_SHEET_SAMPLES);
            float2 apart = sqrt(max(covered - 2, 0) / max(covered * (count * count - 1), 1e-6));    // in pixels
            [loop] for (float y = 0; y < count.y; y++) {
                [loop] for (float x = 0; x < count.x; x++) {
                    float2 offset = (float2(x, y) - (count - 1) / 2) * apart;
                    sum += read_source(texel + right * offset.x + down * offset.y);
                }
            }
            sum /= count.x * count.y;
        }
    }
    return sum;
}

float4 ps_copy(float4 position : SV_Position) : SV_Target {
    return sample_source(position.xy);
}

// ---------------------------------------------------------------------------------------------- blending

float luminosity(float3 c) { return dot(c, float3(0.3, 0.59, 0.11)); }
float lowest(float3 c) { return min(c.r, min(c.g, c.b)); }
float highest(float3 c) { return max(c.r, max(c.g, c.b)); }
float saturation(float3 c) { return highest(c) - lowest(c); }

float3 with_luminosity(float3 c, float l) {
    c += l - luminosity(c);
    float low = lowest(c), high = highest(c);
    if (low < 0)
        c = l + (c - l) * l / (l - low);
    if (high > 1)
        c = l + (c - l) * (1 - l) / (high - l);
    return c;
}

float3 with_saturation(float3 c, float s) {
    float low = lowest(c), high = highest(c);
    return high > low ? (c - low) * s / (high - low) : 0;
}

float3 hard_light(float3 below, float3 above) {
    return above <= 0.5 ? 2 * above * below : 1 - 2 * (1 - above) * (1 - below);
}

float3 soft_light(float3 below, float3 above) {
    float3 d = below <= 0.25 ? ((16 * below - 12) * below + 4) * below : sqrt(below);
    return above <= 0.5 ? below - (1 - 2 * above) * below * (1 - below) : below + (2 * above - 1) * (d - below);
}

// The formulas of the W3C compositing specification, for colours that are not premultiplied.
float3 blend(uint mode, float3 below, float3 above) {
    switch (mode) {
        case 1: return below * above;                               // DIA_MULTIPLY
        case 2: return below + above - below * above;               // DIA_SCREEN
        case 3: return hard_light(above, below);                    // DIA_OVERLAY
        case 4: return min(below, above);                           // DIA_DARKEN
        case 5: return max(below, above);                           // DIA_LIGHTEN
        case 6: return below <= 0 ? 0 : above >= 1 ? 1 : min(1, below / max(1 - above, 1e-6));          // DIA_COLOR_DODGE
        case 7: return below >= 1 ? 1 : above <= 0 ? 0 : 1 - min(1, (1 - below) / max(above, 1e-6));    // DIA_COLOR_BURN
        case 8: return hard_light(below, above);                    // DIA_HARD_LIGHT
        case 9: return soft_light(below, above);                    // DIA_SOFT_LIGHT
        case 10: return abs(below - above);                         // DIA_DIFFERENCE
        case 11: return below + above - 2 * below * above;          // DIA_EXCLUSION
        case 12: return with_luminosity(with_saturation(above, saturation(below)), luminosity(below));  // DIA_HUE
        case 13: return with_luminosity(with_saturation(below, saturation(above)), luminosity(below));  // DIA_SATURATION
        case 14: return with_luminosity(above, luminosity(below));  // DIA_COLOR
        case 15: return with_luminosity(below, luminosity(above));  // DIA_LUMINOSITY
        default: return above;
    }
}

float4 fade_and_clip(float4 color, float2 device) {
    color *= opacity;
    [branch] if (clip != 0 && color.a > 0)
        color *= clip_coverage(clip, device);
    return color;
}

// For modes that need to know the colour below. The result is for normal blending.
float4 blend_with_second(float4 above, float2 device) {
    float4 below = sample_second(device);
    [branch] if (above.a > 0 && below.a > 0) {
        float3 mixed = blend(mode, saturate(below.rgb / below.a), saturate(above.rgb / above.a));
        above.rgb = above.rgb * (1 - below.a) + mixed * above.a * below.a;
    }
    return above;
}

float4 ps_composite(float4 position : SV_Position) : SV_Target {
    float2 device = position.xy + target_origin;
    return fade_and_clip(sample_source(device), device);
}

float4 ps_blend(float4 position : SV_Position) : SV_Target {
    float2 device = position.xy + target_origin;
    return blend_with_second(fade_and_clip(sample_source(device), device), device);
}

float4 ps_sheet(float4 position : SV_Position) : SV_Target {
    float2 device = position.xy + target_origin;
    return fade_and_clip(sample_sheet(device), device);
}

float4 ps_sheet_blend(float4 position : SV_Position) : SV_Target {
    float2 device = position.xy + target_origin;
    return blend_with_second(fade_and_clip(sample_sheet(device), device), device);
}

// ---------------------------------------------------------------------------------------------- filters

// One direction of a Gaussian blur. Each tap sits between two texels, so that one sample reads both.
float4 ps_blur(float4 position : SV_Position) : SV_Target {
    float2 texel = (position.xy - source_origin) * source_scale;
    float4 sum = read_source(texel) * taps[0].x;
    [loop] for (uint i = 1; i < tap_count; i++) {
        float2 tap = (i & 1) != 0 ? taps[i >> 1].zw : taps[i >> 1].xy;
        sum += (read_source(texel + step * tap.y) + read_source(texel - step * tap.y)) * tap.x;
    }
    return sum;
}

float4 ps_color_matrix(float4 position : SV_Position) : SV_Target {
    float4 color = sample_source(position.xy);
    color.rgb = color.a > 0 ? color.rgb / color.a : 0;
    float4 result = matrix_offsets;
    [unroll] for (int row = 0; row < 4; row++)
        result[row] += dot(matrix_rows[row], color);
    return premultiply(saturate(result));
}

float4 ps_drop_shadow(float4 position : SV_Position) : SV_Target {
    float4 color = sample_source(position.xy);
    float4 shadow = premultiply(matrix_rows[0]) * sample_second(position.xy).a;
    return color + shadow * (1 - color.a);
}
