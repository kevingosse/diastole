// What all shaders share: the arrays of dia_frame, and how much of a pixel a shape covers.
// "device" is a position in device pixels, "local" a position in the space of a shape.

struct Instance {               // dia_inst
    float4 rect;
    float4 a, b;
    uint2 rx, ry;               // half floats, corners in the order top left, top right, bottom right, bottom left
    uint2 color, color2;        // half floats, not premultiplied
    uint kind, xform, clip, paint;
    float opacity;
    uint3 pad;
};

struct Transform {              // dia_xform
    float4 m;                   // a b c d
    float2 offset;
    float2 pad;
};

struct Clip {                   // dia_clip
    float4 inverse;
    float2 inverse_offset;
    uint kind, parent;
    float4 rect;
    uint2 rx, ry;
    uint first, count;
    float2 uv;
    float4 pad;
};

struct Paint {                  // dia_paint
    uint kind, flags, first, count;
    float4 p;
    float4 tile;
    float2 gap;
    float2 pad;
};

struct Stop {                   // dia_stop
    float4 color;
    float at;
    float3 pad;
};

StructuredBuffer<Instance> instances : register(t0);
StructuredBuffer<Transform> transforms : register(t1);
StructuredBuffer<Clip> clips : register(t2);
StructuredBuffer<Paint> paints : register(t3);
StructuredBuffer<Stop> stops : register(t4);
StructuredBuffer<float2> points : register(t5);
Texture2D<float> coverage_atlas : register(t6);
Texture2D<float4> color_atlas : register(t7);
Texture2D<float> text_contrast : register(t8);  // 256 coverages x 8 text luminances

SamplerState linear_clamp : register(s0);

cbuffer Target : register(b0) {
    float2 target_origin;       // device position of the render target's top left corner
    float2 target_scale;        // 2 / size of the viewport
    float2 coverage_texel;      // 1 / size of the coverage atlas
    float2 color_texel;         // 1 / size of the colour atlas
};

static const uint CLIP_BOX = 0, CLIP_POLYGON = 1, CLIP_MASK = 2;
static const uint PAINT_LINEAR = 1, PAINT_RADIAL = 2, PAINT_CONIC = 3;
static const uint PAINT_REPEATING = 1, PAINT_OKLAB = 2;

// More than this is cut off, so that a broken frame can't hang the GPU.
static const uint MAX_CLIPS = 64, MAX_POINTS = 4096;

static const float PI = 3.14159265;

float4 to_clip_space(float2 device) {
    float2 ndc = (device - target_origin) * target_scale;
    return float4(ndc.x - 1, 1 - ndc.y, 0, 1);
}

float4 unpack_half4(uint2 packed) {
    return float4(f16tof32(packed.x), f16tof32(packed.x >> 16), f16tof32(packed.y), f16tof32(packed.y >> 16));
}

uint2 pack_half4(float4 color) {
    return f32tof16(color.xz) | f32tof16(color.yw) << 16;
}

float4 premultiply(float4 color) {
    return float4(color.rgb * color.a, color.a);
}

// ---------------------------------------------------------------------------------------------- coverage

// How local coordinates change from one device pixel to the next.
struct Gradients {
    float2 x, y;                // d local.x / d device, d local.y / d device
};

// Local units per device pixel, across vertical and across horizontal edges.
float2 pixel_size(Gradients g) {
    return float2(length(g.x), length(g.y));
}

// The part of a one pixel wide window around p that lies in 0..size, per axis.
float2 overlap(float2 p, float2 size, float2 pixel) {
    return max(0, saturate(p / pixel + 0.5) + saturate((size - p) / pixel + 0.5) - 1);
}

float overlap(float p, float size, float pixel = 1) {
    return max(0, saturate(p / pixel + 0.5) + saturate((size - p) / pixel + 0.5) - 1);
}

float box_coverage(float2 p, float2 size, Gradients g) {
    float2 sides = overlap(p, size, pixel_size(g));
    return sides.x * sides.y;
}

// p is measured from the box's top left corner. Exact for straight edges along the pixel grid. Elsewhere it is the
// distance to the edge, which is what Chromium's GPU rasteriser uses too. wide: slanted edges get up to 1.4 times
// as soft, as Chromium fills all rounded boxes but the simplest.
float rounded_box_coverage(float2 p, float2 size, float4 rx, float4 ry, Gradients g, bool wide = false) {
    float2 pixel = wide ? float2(dot(abs(g.x), 1), dot(abs(g.y), 1)) : pixel_size(g);
    float2 sides = overlap(p, size, pixel);
    float coverage = sides.x * sides.y;
    float4 from_x = float4(p.x, size.x - p.x, size.x - p.x, p.x);
    float4 from_y = float4(p.y, p.y, size.y - p.y, size.y - p.y);
    float4 corner = float4((from_x < rx) && (from_y < ry) && (min(rx, ry) > 0));   // at most one of them
    [branch] if (coverage > 0 && any(corner)) {
        float2 radius = float2(dot(corner, rx), dot(corner, ry));
        float2 q = 1 - float2(dot(corner, from_x), dot(corner, from_y)) / radius;  // (0,0) at the ellipse's centre
        float2 outward = float2(dot(corner, float4(-1, 1, 1, -1)), dot(corner, float4(-1, -1, 1, 1)));
        float distance = max(length(q), 1e-4);
        float2 slope = outward * q / (radius * distance);
        float2 device_slope = slope.x * g.x + slope.y * g.y;
        float per_pixel = wide ? dot(abs(device_slope), 1) : length(device_slope);
        coverage = min(coverage, saturate(0.5 - (distance - 1) / per_pixel));
    }
    return coverage;
}

// Where to sample a slot of an atlas linearly, and how much of it is left there. Its neighbours must not shine in, so
// this gives what sampling would if the slot had a transparent border. at: texels from the slot's corner.
float2 inside_slot(float2 at, float2 size, out float left) {
    float2 inside = clamp(at, 0.5, max(size - 0.5, 0.5));
    float2 fade = saturate(1 - abs(at - inside));
    left = fade.x * fade.y;
    return inside;
}

float slot_coverage(float2 at, float4 slot) {
    float left;
    float2 texel = slot.xy + inside_slot(at, slot.zw, left);
    return coverage_atlas.SampleLevel(linear_clamp, texel * coverage_texel, 0) * left;
}

float4 slot_color(float2 at, float4 slot) {
    float left;
    float2 texel = slot.xy + inside_slot(at, slot.zw, left);
    return color_atlas.SampleLevel(linear_clamp, texel * color_texel, 0) * left;
}

// Integral from minus infinity to u of saturate.
float2 saturate_integral(float2 u) {
    float2 inside = saturate(u);
    return 0.5 * inside * inside + max(u - 1, 0);
}

// How often the polygon winds around a point, on average over the pixel at p. This is the exact area for simple ones.
float polygon_coverage(float2 p, uint first, uint count, Gradients g) {
    bool even_odd = (count >> 31) != 0;
    count = min(count & 0x7fffffff, MAX_POINTS);
    // From local vectors to device pixels.
    float determinant = g.x.x * g.y.y - g.x.y * g.y.x;
    float2x2 to_device = float2x2(g.y.y, -g.x.y, -g.y.x, g.x.x) / determinant;
    float winding = 0;
    float2 from = mul(to_device, points[first + count - 1] - p);
    [loop] for (uint i = 0; i < count; i++) {
        // The edge covers what is to its left, in the rows of the pixel that it passes.
        float2 to = mul(to_device, points[first + i] - p);
        float2 y = clamp(float2(from.y, to.y), -0.5, 0.5);
        if (y.x != y.y) {
            float2 x = from.x + (y - from.y) * ((to.x - from.x) / (to.y - from.y));
            float2 area = saturate_integral(x + 0.5);
            bool steep = abs(x.y - x.x) < 1e-3;
            winding += (y.y - y.x) * (steep ? saturate((x.x + x.y) / 2 + 0.5) : (area.y - area.x) / (x.y - x.x));
        }
        from = to;
    }
    winding = abs(winding);
    return even_odd ? abs(winding - 2 * round(winding / 2)) : min(winding, 1);
}

// The coverage of a clip and all its parents.
float clip_coverage(uint index, float2 device) {
    float coverage = 1;
    [loop] for (uint i = 0; i < MAX_CLIPS && index != 0 && coverage > 0; i++) {
        Clip clip = clips[index];
        // inverse holds a b c d: local.x = a X + c Y + e, local.y = b X + d Y + f
        Gradients g;
        g.x = clip.inverse.xz;
        g.y = clip.inverse.yw;
        float2 p = float2(dot(g.x, device), dot(g.y, device)) + clip.inverse_offset - clip.rect.xy;
        [branch] if (clip.kind == CLIP_POLYGON) {
            coverage *= box_coverage(p, clip.rect.zw, g) > 0
                ? polygon_coverage(p + clip.rect.xy, clip.first, clip.count, g) : 0;
        } else if (clip.kind == CLIP_MASK) {
            coverage *= slot_coverage(p, float4(clip.uv, clip.rect.zw));
        } else {
            coverage *= rounded_box_coverage(p, clip.rect.zw, unpack_half4(clip.rx), unpack_half4(clip.ry), g);
        }
        index = clip.parent;
    }
    return coverage;
}

// ---------------------------------------------------------------------------------------------- gradients

float3 oklab_to_srgb(float3 lab) {
    float3 lms = float3(
        lab.x + 0.3963377774 * lab.y + 0.2158037573 * lab.z,
        lab.x - 0.1055613458 * lab.y - 0.0638541728 * lab.z,
        lab.x - 0.0894841775 * lab.y - 1.2914855480 * lab.z);
    lms = lms * lms * lms;
    float3 rgb = float3(
        4.0767416621 * lms.x - 3.3077115913 * lms.y + 0.2309699292 * lms.z,
        -1.2684380046 * lms.x + 2.6097574011 * lms.y - 0.3413193965 * lms.z,
        -0.0041960863 * lms.x - 0.7034186147 * lms.y + 1.7076147010 * lms.z);
    float3 magnitude = abs(rgb);
    float3 encoded = magnitude <= 0.0031308 ? magnitude * 12.92 : 1.055 * pow(magnitude, 1 / 2.4) - 0.055;
    return rgb < 0 ? -encoded : encoded;
}

// Premultiplied, with Oklab values in rgb.
float4 oklab_to_srgb(float4 color) {
    return color.a > 0 ? float4(oklab_to_srgb(color.rgb / color.a) * color.a, color.a) : 0;
}

// Ordered noise of less than one 8-bit step hides banding. The same pattern as Skia's, so that captures compare.
float3 dither(float4 color, float2 device) {
    uint2 at = uint2(int2(floor(device)));
    uint x = at.x, y = at.y;
    uint order = (y & 1) << 5 | (x & 1) << 4 | (y & 2) << 2 | (x & 2) << 1 | (y & 4) >> 1 | (x & 4) >> 2;
    float noise = order / 64.0 - 63.0 / 128.0;
    return clamp(color.rgb + noise / 255, 0, color.a);
}

// Premultiplied colour of a gradient at a local position. If it's PAINT_OKLAB, the result is still in Oklab.
float4 gradient(uint index, float2 local, Gradients g) {
    Paint paint = paints[index];
    float inside_tile = 1;
    if (paint.tile.z > 0) {
        // Tiles without a gap must join seamlessly. All others have soft edges.
        float2 gap = max(paint.gap, 0), step = paint.tile.zw + gap, p = local - paint.tile.xy;
        p = paint.gap < 0 ? p : p - floor((p + gap / 2) / step) * step;
        float2 sides = paint.gap == 0 ? 1 : overlap(p, paint.tile.zw, pixel_size(g));
        inside_tile = sides.x * sides.y;
        local = paint.tile.xy + p;
    }

    float t;
    if (paint.kind == PAINT_LINEAR) {
        float2 direction = paint.p.zw - paint.p.xy;
        float squared = dot(direction, direction);
        t = squared > 0 ? dot(local - paint.p.xy, direction) / squared : 1e10;
    } else if (paint.kind == PAINT_RADIAL) {
        t = length((local - paint.p.xy) / max(paint.p.zw, 1e-6));
    } else {
        float2 d = local - paint.p.xy;
        t = frac((atan2(d.x, -d.y) - paint.p.z) / (2 * PI));
    }

    uint last = paint.first + max(paint.count, 1) - 1;
    float start = stops[paint.first].at, end = stops[last].at;
    if ((paint.flags & PAINT_REPEATING) != 0 && end > start)
        t = start + frac((t - start) / (end - start)) * (end - start);

    // The last stop at or before t. The limit is for broken numbers: a shader that never ends makes Windows reset the card.
    uint low = paint.first, high = last;
    [loop] for (uint i = 0; i < 16 && low < high; i++) {
        uint middle = (low + high + 1) >> 1;
        if (stops[middle].at <= t)
            low = middle;
        else
            high = middle - 1;
    }
    Stop from = stops[low], to = stops[min(low + 1, last)];
    float4 color = lerp(from.color, to.color, to.at > from.at ? saturate((t - from.at) / (to.at - from.at)) : 0);
    return color * inside_tile;
}

// ---------------------------------------------------------------------------------------------- shadows

// Integral of the normal distribution, from Abramowitz and Stegun 7.1.27. Off by at most 0.00025.
float normal_integral(float x) {
    float z = abs(x) * 0.70710678;
    float d = 1 + z * (0.278393 + z * (0.230389 + z * (0.000972 + z * 0.078108)));
    d *= d;
    float tail = 0.5 / (d * d);
    return x < 0 ? tail : 1 - tail;
}

float2 normal_integral(float2 x) { return float2(normal_integral(x.x), normal_integral(x.y)); }

// Gauss-Legendre quadrature: nodes and weights for 2, 3, 4, 5, 6 and 8 points, one after the other.
static const float2 QUADRATURE[28] = {
    { -0.5773503, 1.0000000 }, { 0.5773503, 1.0000000 },
    { -0.7745967, 0.5555556 }, { 0.0000000, 0.8888889 }, { 0.7745967, 0.5555556 },
    { -0.8611363, 0.3478548 }, { -0.3399810, 0.6521452 }, { 0.3399810, 0.6521452 }, { 0.8611363, 0.3478548 },
    { -0.9061798, 0.2369269 }, { -0.5384693, 0.4786287 }, { 0.0000000, 0.5688889 }, { 0.5384693, 0.4786287 },
    { 0.9061798, 0.2369269 },
    { -0.9324695, 0.1713245 }, { -0.6612094, 0.3607616 }, { -0.2386192, 0.4679139 }, { 0.2386192, 0.4679139 },
    { 0.6612094, 0.3607616 }, { 0.9324695, 0.1713245 },
    { -0.9602899, 0.1012285 }, { -0.7966665, 0.2223810 }, { -0.5255324, 0.3137066 }, { -0.1834346, 0.3626838 },
    { 0.1834346, 0.3626838 }, { 0.5255324, 0.3137066 }, { 0.7966665, 0.2223810 }, { 0.9602899, 0.1012285 } };

// What a rounded corner takes away from a blurred square corner. All lengths in units of sigma.
// from_edges: distance to the two edges that meet at the corner, positive inside.
float blurred_corner_loss(float2 from_edges, float2 radius) {
    // Integrate along the axis on which the arc is steeper. The other way, the integrand has a jump.
    float2 squared = radius * radius;
    if (squared.y * (radius.x - from_edges.x) < squared.x * (radius.y - from_edges.y)) {
        from_edges = from_edges.yx;
        radius = radius.yx;
    }
    float2 range = asin(1 - clamp(from_edges.y + float2(3, -3), 0, radius.y) / radius.y);
    float middle = (range.x + range.y) / 2, half_range = (range.y - range.x) / 2;
    if (half_range <= 0)
        return 0;
    // The wider the blur, the fewer points are enough for an error of half an 8-bit step. One step with 8 points.
    float larger = max(radius.x, radius.y);
    uint count = larger < 1 ? 2 : larger < 1.7 ? 3 : larger < 2.5 ? 4 : larger < 3.4 ? 5 : larger < 4.4 ? 6 : 8;
    uint first = count == 8 ? 20 : count * (count - 1) / 2 - 1;
    float square_edge = normal_integral(-from_edges.x), sum = 0;
    [loop] for (uint i = first; i < first + count; i++) {
        float sine, cosine;
        sincos(middle + half_range * QUADRATURE[i].x, sine, cosine);
        float along = from_edges.y - radius.y * (1 - sine);
        float arc_edge = normal_integral(radius.x * (1 - cosine) - from_edges.x);
        sum += QUADRATURE[i].y * cosine * exp(-0.5 * along * along) * (arc_edge - square_edge);
    }
    return sum * half_range * radius.y * 0.39894228;
}

// A rounded box blurred with a Gaussian, within one 8-bit step of the exact result: the blurred rectangle has a closed
// form, and only the corners need numerical integration.
float blurred_box(float2 p, float2 size, float4 rx, float4 ry, float sigma) {
    p /= sigma;
    size /= sigma;
    rx /= sigma;
    ry /= sigma;
    float2 sides = normal_integral(size - p) - normal_integral(-p);
    float shade = sides.x * sides.y;
    float4 from_x = float4(p.x, size.x - p.x, size.x - p.x, p.x);
    float4 from_y = float4(p.y, p.y, size.y - p.y, size.y - p.y);
    [unroll] for (int i = 0; i < 4; i++) {
        float2 radius = float2(rx[i], ry[i]), from_edges = float2(from_x[i], from_y[i]);
        [branch] if (min(radius.x, radius.y) > 0.01 && all(from_edges < radius + 3))
            shade -= blurred_corner_loss(from_edges, radius);
    }
    return saturate(shade);
}
