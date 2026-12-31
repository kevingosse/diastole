// Draws dia_inst arrays: four vertices per instance, one instanced draw for every kind.
#include "common.hlsli"

Texture2D<float4> image : register(t9);

static const uint BOX = 0, SHADOW = 1, INSET = 2, GLYPH = 3, MASK = 4, IMAGE = 5, ARC = 6, LINE = 7;

// Flags of dia_inst.kind
static const uint DASHED = 1u << 8, DOTTED = 1u << 9, DOUBLE = 1u << 10, STYLES = DASHED | DOTTED | DOUBLE;
static const uint SIDE_SHIFT = 12, ALL_SIDES = 0xf;
static const uint NO_FILL = 1u << 16, COLOR_PAGE = 1u << 17, NO_AA = 1u << 18;

// Flags of Varyings.traits, above the kind. Worked out per vertex to spare the pixel shader the lookups.
static const uint FLAT = 1u << 8;           // every pixel has the colour in Varyings.color
static const uint CLIPPED = 1u << 9;        // some clip cuts through this instance
static const uint PAINTED = 1u << 10;       // filled with a gradient
static const uint BORDERED = 1u << 11;
static const uint FROM_COLOR_PAGE = 1u << 12;
static const uint SCALED = 1u << 13;        // glyphs: not one texel per pixel
static const uint WIDE_EDGE = 1u << 14;     // boxes: see rounded_box_coverage
static const uint HARD = 1u << 15;          // boxes: no soft edges
static const uint UNDER_OPAQUE = 1u << 16;  // shadows: the box above has an opaque fill
static const uint NEAREST = 1u << 17;       // images
static const uint TWO_COLORS = 1u << 18;    // the gradient is only two colours along a line, see set_two_colors
static const uint OKLAB = 1u << 19;         // the gradient is mixed in Oklab
static const uint CAP_SHIFT = 20;           // strokes
static const uint CONTRAST_SHIFT = 24;      // glyphs: row of text_contrast

static const uint BUTT = 0, ROUND = 1, SQUARE = 2;

struct Varyings {
    float4 position : SV_Position;
    nointerpolation uint index : INDEX;
    nointerpolation uint traits : TRAITS;
    nointerpolation float3 local_x : LOCAL_X;   // device (x, y, 1) to local.x. Glyphs: to texels of the atlas
    nointerpolation float3 local_y : LOCAL_Y;
    nointerpolation float4 color : COLOR;       // fill, premultiplied, times opacity
    // Local rectangle, low and high corner, in which a box shows nothing but its fill, and a shadow nothing at all.
    // Most pixels of large boxes are in there, and skip everything about edges.
    nointerpolation float4 plain : PLAIN;
    // From the instance. Reading these from the buffer for every pixel takes longer than all the rest on small GPUs.
    nointerpolation float4 rect : RECT;
    nointerpolation uint4 a : A;                // the bits of floats. With TWO_COLORS: both colours, as half floats
    nointerpolation uint4 radii : RADII;        // rx and ry, half floats
};

// ---------------------------------------------------------------------------------------------- vertices

static const float ALIGNED = 1.0 / 256;         // edges closer than this to the pixel grid count as aligned

Varyings nothing() {
    Varyings v = (Varyings)0;
    v.position = float4(-2, -2, 0, 1);
    return v;
}

// Skia picks one of eight contrast curves by the luminance of the text colour, of which it first drops all but three
// bits per channel.
uint contrast_row(float3 color) {
    uint3 c = uint3(saturate(color) * 255 + 0.5) >> 5;
    c = c << 5 | c << 2 | c >> 1;
    return ((c.r * 54 + c.g * 183 + c.b * 19) >> 8) >> 5;
}

// Shrinks the device rectangle low..high to what the clips leave of it, if it may. Returns whether pixels still have
// to be tested one by one.
bool apply_clips(uint index, bool shrinkable, inout float2 low, inout float2 high) {
    bool cuts = false;
    [loop] for (uint i = 0; i < MAX_CLIPS && index != 0; i++) {
        Clip clip = clips[index];
        index = clip.parent;
        float2 scale = clip.inverse.xw;
        if (any(clip.inverse.yz != 0) || any(scale == 0)) {
            cuts = true;
            continue;
        }
        float2 a = (clip.rect.xy - clip.inverse_offset) / scale;
        float2 b = (clip.rect.xy + clip.rect.zw - clip.inverse_offset) / scale;
        float2 clip_low = min(a, b), clip_high = max(a, b);
        float2 outer_low = floor(clip_low + ALIGNED), outer_high = ceil(clip_high - ALIGNED);
        if (any(low >= outer_high) || any(high <= outer_low)) {
            low = high = 0;
            return false;
        }
        if (shrinkable) {
            low = max(low, outer_low);
            high = min(high, outer_high);
        }
        float4 rx = unpack_half4(clip.rx), ry = unpack_half4(clip.ry);
        float2 radius = float2(max(max(rx.x, rx.y), max(rx.z, rx.w)), max(max(ry.x, ry.y), max(ry.z, ry.w))) / abs(scale);
        bool within = all(low >= clip_low - ALIGNED) && all(high <= clip_high + ALIGNED);
        bool2 clear_of_corners = low >= clip_low + radius && high <= clip_high - radius;
        if (clip.kind != CLIP_BOX || !within || (all(radius > 0) && !any(clear_of_corners)))
            cuts = true;
    }
    return cuts;
}

// Whether Chromium has a special case for a box with these corners: four equal quarter circles, not turned, or a circle.
bool has_simple_corners(Instance inst, float4 m) {
    float4 rx = unpack_half4(inst.rx), ry = unpack_half4(inst.ry);
    bool equal = all(rx == rx.x) && all(ry == rx.x);
    bool upright = (m.y == 0 && m.z == 0 && abs(m.x) == abs(m.w)) || (m.x == 0 && m.w == 0 && abs(m.y) == abs(m.z));
    bool circle = inst.rect.z == inst.rect.w && abs(2 * rx.x - inst.rect.z) < 0.01;
    return equal && (upright || circle);
}

// See Varyings.plain. margin: half a device pixel in local units.
float4 plain_area(Instance inst, uint kind, bool bordered, float2 margin) {
    float4 rx = unpack_half4(inst.rx), ry = unpack_half4(inst.ry), widths = 0;      // top, right, bottom, left
    if (bordered)
        widths = inst.a;
    if (kind == INSET)
        widths = 3.2 * inst.a.z + max(inst.a.w, 0) + float4(inst.a.y, -inst.a.x, -inst.a.y, inst.a.x);
    widths = max(widths, 0);
    // This part of a radius is where a square touches a circle from the inside.
    float4 radii = float4(max(ry.x, ry.y), max(rx.y, rx.z), max(ry.z, ry.w), max(rx.w, rx.x));
    float4 insets = widths + 0.2929 * max(radii - (bordered ? widths : 0), 0) + 2 * margin.yxyx;
    return float4(inst.rect.xy + insets.wx, inst.rect.xy + inst.rect.zw - insets.yz);
}

// Most gradients are two colours along a straight line. Their pixels don't have to look at the paint: color.xyz says how
// far along the line a device position (x, y, 1) is, color.w is the opacity, and a holds the colours.
void set_two_colors(inout Varyings v, Instance inst) {
    Paint paint = paints[inst.paint];
    if (paint.kind != PAINT_LINEAR || paint.count != 2 || (paint.flags & PAINT_REPEATING) != 0 || paint.tile.z > 0)
        return;
    Stop from = stops[paint.first], to = stops[paint.first + 1];
    float2 direction = paint.p.zw - paint.p.xy;
    float squared = dot(direction, direction) * (to.at - from.at);
    if (!(squared > 0))
        return;
    direction /= squared;
    v.color.xyz = direction.x * v.local_x + direction.y * v.local_y;
    v.color.z -= dot(direction, paint.p.xy) + from.at / (to.at - from.at);
    v.color.w = inst.opacity;
    v.a = uint4(pack_half4(from.color), pack_half4(to.color));
    v.traits |= TWO_COLORS;
}

Varyings vs_main(uint vertex : SV_VertexID, uint index : INDEX) {
    Instance inst = instances[index];
    uint kind = inst.kind & 0xff, cap = uint(inst.b.x);
    float2 corner = float2(vertex & 1, vertex >> 1);
    bool bordered = kind == BOX && any(inst.a > 0) && inst.color2.y >> 16 != 0;
    bool filled = (inst.kind & NO_FILL) == 0;

    Varyings v;
    v.index = index;
    v.traits = kind;
    v.color = premultiply(unpack_half4(inst.color)) * inst.opacity;
    v.plain = 0;
    v.rect = inst.rect;
    v.a = asuint(inst.a);
    v.radii = uint4(inst.rx, inst.ry);
    if (kind == BOX && !filled)
        v.color = 0;
    else if (inst.paint != 0)
        v.traits |= PAINTED | ((paints[inst.paint].flags & PAINT_OKLAB) != 0 ? OKLAB : 0);
    if (kind == MASK)
        v.traits |= SCALED;
    if (bordered)
        v.traits |= BORDERED;

    if (kind == GLYPH) {
        float2 low = inst.rect.xy, high = low + inst.rect.zw, texels_per_pixel = 1;
        if (all(abs(inst.rect.zw - inst.a.zw) < 0.01)) {
            low = floor(low + 0.5);
            high = low + inst.a.zw;
            v.local_x = float3(1, 0, inst.a.x - low.x);
            v.local_y = float3(0, 1, inst.a.y - low.y);
        } else {
            texels_per_pixel = inst.a.zw / max(inst.rect.zw, 1e-3);
            v.local_x = float3(texels_per_pixel.x, 0, inst.a.x - low.x * texels_per_pixel.x);
            v.local_y = float3(0, texels_per_pixel.y, inst.a.y - low.y * texels_per_pixel.y);
            v.traits |= SCALED;
            low -= 0.5 / texels_per_pixel;
            high += 0.5 / texels_per_pixel;
        }
        // Text with a gradient counts as black: for background-clip, Chromium draws it as a black mask.
        v.traits |= (inst.paint != 0 ? 0 : contrast_row(unpack_half4(inst.color).rgb)) << CONTRAST_SHIFT;
        if ((inst.kind & COLOR_PAGE) != 0)
            v.traits |= FROM_COLOR_PAGE;
        if (inst.clip != 0 && apply_clips(inst.clip, true, low, high))
            v.traits |= CLIPPED;
        v.position = to_clip_space(lerp(low, high, corner));
        return v;
    }

    Transform transform = transforms[inst.xform];
    float4 m = transform.m;
    float determinant = m.x * m.w - m.y * m.z;
    if (abs(determinant) < 1e-12 || inst.opacity <= 0)
        return nothing();
    v.local_x = float3(m.w, -m.z, m.z * transform.offset.y - m.w * transform.offset.x) / determinant;
    v.local_y = float3(-m.y, m.x, m.y * transform.offset.x - m.x * transform.offset.y) / determinant;
    if (kind == BOX && !bordered && any(inst.rx) && any(inst.ry) && !has_simple_corners(inst, m))
        v.traits |= WIDE_EDGE;
    if (kind == BOX && !bordered && inst.paint != 0)
        set_two_colors(v, inst);
    if (kind == LINE || kind == ARC)
        v.traits |= cap << CAP_SHIFT;
    if (kind == BOX && (inst.kind & NO_AA) != 0 && !any(inst.rx) && !any(inst.ry))
        v.traits |= HARD;
    if (kind == SHADOW && inst.b.x != 0)
        v.traits |= UNDER_OPAQUE;
    if (kind == IMAGE && inst.b.y != 0)
        v.traits |= NEAREST;
    // Half a device pixel, in local units: how far soft edges reach.
    float2 margin = 0.5 * float2(abs(v.local_x.x) + abs(v.local_x.y), abs(v.local_y.x) + abs(v.local_y.y));
    if (kind == BOX || kind == SHADOW || kind == INSET)
        v.plain = plain_area(inst, kind, bordered, margin);
    if ((kind == SHADOW || kind == INSET) && inst.a.z < 0.2 * max(margin.x, margin.y))
        v.a.z = 0;              // too little blur to be seen

    if (kind == LINE) {
        // A long diagonal line gets a slim quad along its direction, not its whole bounding box.
        float2 along = inst.rect.zw - inst.rect.xy;
        float len = length(along);
        along = len > 0 ? along / len : float2(1, 0);
        float2 across = float2(-along.y, along.x);
        float half_pixel = max(margin.x, margin.y), side = max(inst.a.x, half_pixel) + half_pixel * 1.5;
        float2 local = inst.rect.xy + along * lerp(-side, len + side, corner.x) + across * lerp(-side, side, corner.y);
        v.position = to_clip_space(float2(dot(m.xz, local), dot(m.yw, local)) + transform.offset);
        if (inst.clip != 0)
            v.traits |= CLIPPED;
        return v;
    }

    float2 low = inst.rect.xy, high = inst.rect.xy + inst.rect.zw;
    if (kind == SHADOW) {
        low += inst.a.xy - inst.a.w - 3 * inst.a.z;
        high += inst.a.xy + inst.a.w + 3 * inst.a.z;
    } else if (kind == ARC) {
        float reach = inst.a.x + max(inst.a.y, max(margin.x, margin.y)) * (cap == SQUARE ? 1.4143 : 1);
        low = inst.rect.xy - reach;
        high = inst.rect.xy + reach;
    } else if (kind == MASK) {
        // The soft edge of an enlarged mask reaches half a texel outwards.
        float2 beyond = max(0, 0.5 * inst.rect.zw / max(inst.a.zw, 1) - 1.01 * margin);
        low -= beyond;
        high += beyond;
    }

    if ((m.y == 0 && m.z == 0) || (m.x == 0 && m.w == 0)) {
        // No rotation, or by a quarter turn: the quad is a device rectangle, which clips can shrink.
        float2 a = float2(dot(m.xz, low), dot(m.yw, low)) + transform.offset;
        float2 b = float2(dot(m.xz, high), dot(m.yw, high)) + transform.offset;
        low = min(a, b);
        high = max(a, b);
        float2 snapped_low = floor(low + 0.5), snapped_high = floor(high + 0.5);
        bool aligned = all(abs(low - snapped_low) < ALIGNED) && all(abs(high - snapped_high) < ALIGNED);
        if (aligned || (inst.kind & NO_AA) != 0) {
            low = snapped_low;
            high = snapped_high;
            bool square = !any(inst.rx) && !any(inst.ry);
            if (kind == BOX && square && !bordered && inst.paint == 0)
                v.traits |= FLAT;
        } else {
            low -= 0.5;
            high += 0.5;
        }
        if (inst.clip != 0 && apply_clips(inst.clip, true, low, high))
            v.traits |= CLIPPED;
        v.position = to_clip_space(lerp(low, high, corner));
        return v;
    }

    float2 local = lerp(low - margin, high + margin, corner);
    v.position = to_clip_space(float2(dot(m.xz, local), dot(m.yw, local)) + transform.offset);
    if (inst.clip != 0) {
        float2 center = (low + high) / 2, extent = (high - low) / 2 + margin;
        float2 device_center = float2(dot(m.xz, center), dot(m.yw, center)) + transform.offset;
        float2 device_extent = float2(dot(abs(m.xz), extent), dot(abs(m.yw), extent));
        low = device_center - device_extent;
        high = device_center + device_extent;
        if (apply_clips(inst.clip, false, low, high))
            v.traits |= CLIPPED;
        else if (all(low == high))
            return nothing();
    }
    return v;
}

// ---------------------------------------------------------------------------------------------- borders
//
// Browsers decide in the box's own pixels where dashes, dots and double lines are, and then transform all of it. So
// everything here is measured in those, and the size of a device pixel only counts for the edges.

// The gap that makes a whole number of dashes fit, like Blink's SelectBestDashGap.
float best_gap(float len, float dash, float gap, bool closed) {
    float fewer = floor((closed ? len : len + gap) / (dash + gap));
    float gaps = closed ? fewer : fewer - 1;
    float wide = (len - fewer * dash) / max(gaps, 1), narrow = (len - (fewer + 1) * dash) / (gaps + 1);
    return gaps < 1 ? max(narrow, 0) : narrow <= 0 || abs(wide - gap) < abs(narrow - gap) ? wide : narrow;
}

// The dash and gap lengths Blink uses for a line of this length.
float2 dash_pattern(float len, float width, bool closed) {
    float dash = width * (width >= 3 ? 2 : 3), gap = width * (width >= 3 ? 1 : 2);
    if (len <= 2 * dash)
        return float2(len, 1);
    float two_dashes = 2 * dash + (closed ? 2 : 1) * gap;
    if (len <= two_dashes)
        return float2(dash, gap) * len / two_dashes;
    return float2(dash, best_gap(len, dash, gap, closed));
}

// Dots up to 3 pixels wide are squares on whole pixels. Blink keeps complete ones at both ends of a line, and moves the
// others by a pixel if they don't fit.
float small_dots(float along, float len, float width, float pixel) {
    // For the length of the line, modulo two widths: how much longer the end dots are, how far the second dot moves,
    // whether the last dot stands alone.
    static const int3 RULES[12] = { int3(1, 1, 0), int3(0, 0, 0),
        int3(0, -1, 1), int3(0, -1, 0), int3(0, 0, 0), int3(0, 1, 0),
        int3(1, 1, 1), int3(0, -1, 1), int3(0, -1, 0), int3(0, 0, 0), int3(0, 1, 0), int3(0, 1, 1) };
    uint w = clamp(uint(width + 0.5), 1, 3);
    int3 rule = RULES[w * (w - 1) + uint(len + 0.5) % (2 * w)];
    float start = any(rule != 0) ? 2 * width + rule.y : 0, end = rule.z != 0 ? len - width - rule.x - 1 : len;
    float nearest = max(0, floor((along - start + width / 2) / (2 * width)));
    float dots = overlap(along - start - nearest * 2 * width, width, pixel) * overlap(along - start, end - start, pixel);
    if (start != 0)
        dots = max(dots, overlap(along, width + rule.x, pixel));
    if (rule.z != 0)
        dots = max(dots, overlap(along - len + width + rule.x, width + rule.x, pixel));
    return dots;
}

// Blink makes the distance between round dots this much smaller, so that the last one is never lost.
static const float DOT_SLACK = 0.01;

// from: the way here from the middle of the dot.
float round_dot(float2 from, float width, Gradients g) {
    float distance = max(length(from), 1e-4);
    return saturate(0.5 + (width / 2 - distance) / length((from.x * g.x + from.y * g.y) / distance));
}

// One straight side. along: from its start, across: from the outer edge. g: of these two.
float straight_dashes(float along, float across, float len, float width, bool dotted, Gradients g) {
    if (width <= 0)
        return 0;
    float2 pixel = pixel_size(g);
    if (dotted && width > 3) {
        float period = best_gap(len, width, width, false) + width - DOT_SLACK;
        float nearest = clamp(floor((along - width / 2) / period + 0.5), 0, floor((len - width) / period + 0.01));
        return round_dot(float2(along - width / 2 - nearest * period, across - width / 2), width, g);
    }
    float covered = overlap(across, width, pixel.y);
    if (dotted)
        return covered * small_dots(along, len, width, pixel.x);
    float2 pattern = dash_pattern(len, width, false);
    float period = pattern.x + pattern.y;
    float nearest = floor((along + pattern.y / 2) / period);
    return covered * overlap(along - nearest * period, pattern.x, pixel.x) * overlap(along, len, pixel.x);
}

// The middle of a rounded border, as a line that runs clockwise from the end of the top left corner.
struct BorderLine {
    float2 size;
    float4 rx, ry;
    float4 straight;            // length of the sides: top, right, bottom, left
    float4 arcs;                // length of the corner after each side
    float4 starts;              // of each side
    float total;
};

BorderLine border_line(float2 size, float4 rx, float4 ry) {
    BorderLine l;
    l.size = size;
    l.rx = rx;
    l.ry = ry;
    l.straight = max(0, float4(size.x - rx.x - rx.y, size.y - ry.y - ry.z, size.x - rx.z - rx.w, size.y - ry.w - ry.x));
    // Ramanujan's formula for ellipses, shortened because Skia measures an arc as a few straight lines. That decides
    // where the dashes end up.
    float4 radius = max(rx, ry);
    float4 half_angle = PI / 4 / (radius > 28 ? 8 : radius > 7.1 ? 4 : radius > 2.4 ? 2 : 1);
    l.arcs = (PI / 4 * (3 * (rx + ry) - sqrt((3 * rx + ry) * (rx + 3 * ry))) * sin(half_angle) / half_angle).yzwx;
    l.starts = float4(0, l.straight.x + l.arcs.x, l.straight.x + l.arcs.x + l.straight.y + l.arcs.y,
        l.straight.x + l.arcs.x + l.straight.y + l.arcs.y + l.straight.z + l.arcs.z);
    l.total = l.starts.w + l.straight.w + l.arcs.w;
    return l;
}

// How far along the line the point nearest to p is. direction: that of the line there.
float position_on_line(BorderLine l, float2 p, out float2 direction) {
    float4 from_x = float4(p.x, l.size.x - p.x, l.size.x - p.x, p.x);
    float4 from_y = float4(p.y, p.y, l.size.y - p.y, l.size.y - p.y);
    float4 corner = float4((from_x < l.rx) && (from_y < l.ry));
    float4 depth = abs(float4(p.y, l.size.x - p.x, l.size.y - p.y, p.x));
    float nearest = min(min(depth.x, depth.y), min(depth.z, depth.w));
    float along = nearest == depth.x ? l.starts.x + p.x - l.rx.x
        : nearest == depth.y ? l.starts.y + p.y - l.ry.y
        : nearest == depth.z ? l.starts.z + l.size.x - l.rx.z - p.x
        : l.starts.w + l.size.y - l.ry.w - p.y;
    direction = nearest == depth.x || nearest == depth.z ? float2(1, 0) : float2(0, 1);
    if (any(corner)) {
        float2 q = 1 - float2(dot(corner, from_x), dot(corner, from_y)) / float2(dot(corner, l.rx), dot(corner, l.ry));
        bool from_side = corner.x + corner.z > 0;   // this arc starts at a vertical side
        float turned = (from_side ? atan2(q.y, q.x) : atan2(q.x, q.y)) / (PI / 2);
        along = dot(corner, (l.starts + l.straight).wxyz) + turned * dot(corner, l.arcs.wxyz);
        // At a right angle to the way out from the corner's centre.
        direction = normalize(float2(from_side ? -q.y : q.y, q.x) * float2(dot(corner, l.rx), dot(corner, l.ry)) + 1e-6);
    }
    return along;
}

float2 point_on_line(BorderLine l, float along) {
    float4 past = along - l.starts, turned = saturate((past - l.straight) / max(l.arcs, 1e-4)) * PI / 2;
    past = min(past, l.straight);
    float4 s = sin(turned), c = 1 - cos(turned);
    return along < l.starts.y ? float2(l.rx.x + past.x + l.rx.y * s.x, l.ry.y * c.x)
        : along < l.starts.z ? float2(l.size.x - l.rx.z * c.y, l.ry.y + past.y + l.ry.z * s.y)
        : along < l.starts.w ? float2(l.size.x - l.rx.z - past.z - l.rx.w * s.z, l.size.y - l.ry.w * c.z)
        : float2(l.rx.x * c.w, l.size.y - l.ry.w - past.w - l.ry.x * s.w);
}

float curved_dashes(BorderLine l, float2 p, float width, bool dotted, Gradients g) {
    float2 direction;
    float along = position_on_line(l, p, direction), total = floor(l.total);
    float2 pattern = !dotted ? dash_pattern(total, width, true)
        : float2(width, width > 3 ? best_gap(total, width, width, true) : width);
    float period = pattern.x + pattern.y;
    float pixel = length(direction.x * g.x + direction.y * g.y);
    float coverage = overlap(along - floor((along + pattern.y / 2) / period) * period, pattern.x, pixel);
    if (dotted && width > 3) {
        period -= DOT_SLACK;
        float before = floor(along / period) * period, after = before + period;
        after = after < l.total ? after : 0;
        float2 from_one = p - point_on_line(l, before), from_other = p - point_on_line(l, after);
        coverage = round_dot(dot(from_one, from_one) < dot(from_other, from_other) ? from_one : from_other, width, g);
    }
    return coverage;
}

// Coverage of the box that is left when each side moves inwards.
float inset_coverage(float2 p, float2 size, float4 rx, float4 ry, float4 inset, Gradients g) {
    float2 inner = size - float2(inset.w + inset.y, inset.x + inset.z);
    return any(inner <= 0) ? 0
        : rounded_box_coverage(p - inset.wx, inner, max(0, rx - inset.wyyw), max(0, ry - inset.xxzz), g);
}

// How much of the pixel belongs to the sides this instance draws. Two sides meet on the line from the outer to the
// inner corner. from_edges and widths: top, right, bottom, left.
float side_share(uint sides, float4 from_edges, float4 widths, Gradients g, bool all_opaque) {
    float4 depth = widths > 0 ? from_edges / widths : 1e10;
    float2 slopes[4] = { g.y / widths.x, -g.x / widths.y, -g.y / widths.z, g.x / widths.w };
    float mine = 1e9, other = 1e9;
    int my_side = -1, other_side = -1;
    [unroll] for (int i = 0; i < 4; i++) {
        if ((sides >> i & 1) != 0) {
            if (depth[i] < mine) { mine = depth[i]; my_side = i; }
        } else {
            if (depth[i] < other) { other = depth[i]; other_side = i; }
        }
    }
    if (my_side < 0 || other_side < 0)
        return my_side < 0 ? 0 : 1;
    float distance = (other - mine) / length(slopes[other_side] - slopes[my_side]);
    // The first of two sides reaches under the soft edge of the second, so that nothing shines through the joint.
    return saturate(0.5 + distance + (all_opaque && my_side < other_side ? 1 : 0));
}

// Coverage of the border. outer: coverage of the whole box.
float border_coverage(uint kind, float2 p, float2 size, float4 rx, float4 ry, float4 widths, Gradients g, float outer,
                      bool all_opaque) {
    float4 from_edges = float4(p.y, size.x - p.x, size.y - p.y, p.x);
    float ring = outer - inset_coverage(p, size, rx, ry, widths, g);
    [branch] if ((kind & DOUBLE) != 0) {
        // Two lines of a third each. Below three pixels there is no room for the gap.
        float4 third = floor(widths / 3 + 0.5), two_thirds = floor(widths * 2 / 3 + 0.5);
        two_thirds = widths < 2.99 ? third : two_thirds;
        float gap = 0;
        [loop] for (uint edge = 0; edge < 2; edge++) {
            float inner = inset_coverage(p, size, rx, ry, edge == 0 ? third : two_thirds, g);
            gap += edge == 0 ? inner : -inner;
        }
        ring -= max(gap, 0);
    } else if ((kind & (DASHED | DOTTED)) != 0) {
        bool dotted = (kind & DOTTED) != 0;
        [branch] if (any(rx) && any(ry)) {
            float4 depth = widths > 0 ? from_edges / widths : 1e10;
            float4 nearest = float4(depth == min(min(depth.x, depth.y), min(depth.z, depth.w)));
            float width = dot(widths, nearest) / max(dot(1, nearest), 1);
            float4 inset = floor(widths / 2 + 0.01);
            BorderLine l = border_line(size - inset.wx - inset.yz, max(0, rx - inset.wyyw), max(0, ry - inset.xxzz));
            ring *= curved_dashes(l, p - inset.wx, width, dotted, g);
        } else {
            // In the corners, two sides draw the same dot or dash. Its edges don't get heavier by that.
            uint sides = (kind >> SIDE_SHIFT) & ALL_SIDES;
            sides = sides == 0 ? ALL_SIDES : sides;
            ring = 0;
            [loop] for (uint i = 0; i < 4; i++) {
                bool upright = (i & 1) != 0;
                Gradients side;
                side.x = upright ? g.y : g.x;
                side.y = (upright ? g.x : g.y) * (i == 1 || i == 2 ? -1 : 1);
                ring = max(ring, (sides >> i & 1) != 0 ? straight_dashes(upright ? p.y : p.x, from_edges[i], upright ? size.y : size.x, widths[i], dotted, side) : 0);
            }
        }
    }
    uint drawn = (kind >> SIDE_SHIFT) & ALL_SIDES;
    if (drawn != 0 && drawn != ALL_SIDES)
        ring *= side_share(drawn, from_edges, widths, g, all_opaque);
    return max(ring, 0);
}

// ---------------------------------------------------------------------------------------------- strokes

// Coverage of a stroke of this half thickness, at a distance from its centre line. One that is thinner than a pixel is
// drawn as wide as a pixel but paler, which keeps slanted hairlines smooth. Chromium does the same.
float stroke(float distance, float half_thickness) {
    float drawn = max(half_thickness, 0.5);
    return overlap(distance + drawn, 2 * drawn) * min(2 * half_thickness, 1);
}

// p: from the centre. All lengths in device pixels.
float arc_coverage(float2 p, float radius, float half_thickness, float middle, float half_sweep, uint cap) {
    float ring = stroke(length(p) - radius, half_thickness);
    if (half_sweep >= PI)
        return ring;
    float sine, cosine;
    sincos(middle, sine, cosine);
    p = float2(p.x * cosine + p.y * sine, abs(p.y * cosine - p.x * sine));     // the arc is now symmetric to the x axis
    sincos(half_sweep, sine, cosine);
    float beyond = p.y * cosine - p.x * sine;       // past the end, along the stroke
    float outwards = p.x * cosine + p.y * sine;     // from the centre, in the direction of the end
    if (outwards <= 0)
        return beyond > 0 ? 0 : ring;
    if (cap == ROUND)
        return beyond <= 0 ? ring : stroke(length(float2(beyond, outwards - radius)), half_thickness);
    if (cap == SQUARE && beyond > 0)
        return stroke(outwards - radius, half_thickness) * saturate(0.5 + half_thickness - beyond);
    return cap == SQUARE ? ring : ring * saturate(0.5 - beyond);
}

float line_coverage(float2 p, float2 to, float half_thickness, uint cap, Gradients g) {
    float len = length(to);
    float2 direction = len > 0 ? to / len : float2(1, 0);
    float along_pixel = length(direction.x * g.x + direction.y * g.y);
    float across_pixel = length(direction.x * g.y - direction.y * g.x);
    float along = dot(p, direction) / along_pixel, across = (direction.x * p.y - direction.y * p.x) / across_pixel;
    len /= along_pixel;
    half_thickness /= across_pixel;
    if (cap == ROUND) {
        float past_end = max(0, max(-along, along - len));
        return stroke(length(float2(past_end, across)), half_thickness);
    }
    float extra = cap == SQUARE ? half_thickness : 0;
    return stroke(across, half_thickness) * overlap(along + extra, len + 2 * extra);
}

// ---------------------------------------------------------------------------------------------- pixels

// The compiler copies a function to every place that uses it, and drivers take long for large shaders. So everything
// expensive has a single place here, which all kinds of instances go through.

float4 fill_color(Varyings v, float2 local, float2 device, Gradients g) {
    float4 color = v.color;
    [branch] if ((v.traits & PAINTED) != 0) {
        [branch] if ((v.traits & TWO_COLORS) != 0)
            color = lerp(unpack_half4(v.a.xy), unpack_half4(v.a.zw), saturate(dot(v.color.xyz, float3(device, 1))));
        else
            color = gradient(instances[v.index].paint, local, g);
        [branch] if ((v.traits & OKLAB) != 0)
            color = oklab_to_srgb(color);
        color *= (v.traits & TWO_COLORS) != 0 ? v.color.w : instances[v.index].opacity;
        color.rgb = dither(color, device);
    }
    return color;
}

// Corner radii of a box after it grew on all sides. Small corners grow less, and square ones stay square.
float4 grown_radii(float4 radii, float by) {
    float4 rest = 1 - saturate(radii / max(by, 1e-6));
    return by > 0 ? radii + by * (1 - rest * rest * rest) : max(0, radii + by);
}

// a: offset, sigma and spread of the shadow. outer: how much of the pixel the box itself covers.
float shadow_coverage(Varyings v, bool inner, float2 p, float4 rx, float4 ry, float4 a, float outer, Gradients g) {
    float visible = inner ? outer : (v.traits & UNDER_OPAQUE) != 0 ? outer < 1 : 1 - outer;
    float2 size = v.rect.zw;
    float shade = 0;
    [branch] if (visible > 0) {
        float growth = inner ? -a.w : a.w;
        p -= a.xy;
        [branch] if (growth != 0) {
            p += growth;
            size += 2 * growth;
            rx = grown_radii(rx, growth);
            ry = grown_radii(ry, growth);
        }
        [branch] if (all(size > 0)) {
            [branch] if (a.z > 0)
                shade = blurred_box(p, size, rx, ry, a.z);
            else
                shade = rounded_box_coverage(p, size, rx, ry, g);
        }
    }
    return visible * (inner ? 1 - shade : shade);
}

float4 image_color(Varyings v, float2 p, float4 part, Gradients g) {
    float2 scale = part.zw / v.rect.zw;
    float4 color;
    [branch] if ((v.traits & NEAREST) != 0) {
        color = image.Load(int3(clamp(floor(p * scale), 0, part.zw - 1) + part.xy, 0));
    } else {
        // Like Chromium, start from the smallest mip level that still has a texel for every device pixel.
        float width, height;
        image.GetDimensions(width, height);
        float2 texels_per_pixel = scale * pixel_size(g);
        float level = floor(log2(max(min(texels_per_pixel.x, texels_per_pixel.y) * 1.001, 1)));
        float half_texel = 0.5 * exp2(level);
        float2 texel = part.xy + clamp(p * scale, min(half_texel, part.zw / 2), max(part.zw - half_texel, part.zw / 2));
        color = image.SampleLevel(linear_clamp, texel / float2(width, height), level);
    }
    return color;
}

float stroke_coverage(Varyings v, uint kind, float2 p, float4 a, Gradients g) {
    uint cap = v.traits >> CAP_SHIFT & 3;
    float coverage;
    [branch] if (kind == LINE) {
        coverage = line_coverage(p, v.rect.zw - v.rect.xy, a.x, cap, g);
    } else {
        float2 pixel = pixel_size(g);
        float scale = 2 / (pixel.x + pixel.y);
        coverage = arc_coverage(p / pixel, a.x * scale, a.y * scale, a.z, a.w, cap);
    }
    return coverage;
}

float4 ps_main(Varyings v) : SV_Target {
    float2 device = v.position.xy + target_origin;
    float4 color = v.color;
    [branch] if ((v.traits & FLAT) == 0) {
        float2 local = float2(dot(v.local_x, float3(device, 1)), dot(v.local_y, float3(device, 1)));
        Gradients g;
        g.x = v.local_x.xy;
        g.y = v.local_y.xy;
        uint kind = v.traits & 0xff;
        float coverage = kind == SHADOW || kind == INSET ? 0 : 1;       // of the fill
        float4 beside = 0;                                              // a border, or a picture instead of the fill
        [branch] if (!(all(local > v.plain.xy) && all(local < v.plain.zw))) {
            float4 a = asfloat(v.a), rx = unpack_half4(v.radii.xy), ry = unpack_half4(v.radii.zw);
            float2 p = local - v.rect.xy, reach = float2(dot(abs(g.x), 1), dot(abs(g.y), 1));
            float outer = 0;
            [branch] if ((v.traits & HARD) != 0)
                outer = 1;
            else if ((kind <= INSET || kind == IMAGE) && all(p > -reach) && all(p < v.rect.zw + reach))
                outer = rounded_box_coverage(p, v.rect.zw, rx, ry, g, (v.traits & WIDE_EDGE) != 0);

            [branch] switch (kind) {
                case BOX:
                    coverage = outer;
                    [branch] if ((v.traits & BORDERED) != 0) {
                        Instance inst = instances[v.index];
                        float4 border = unpack_half4(inst.color2);
                        float ring = border_coverage(inst.kind, p, v.rect.zw, rx, ry, a, g, outer, inst.b.x != 0);
                        beside = premultiply(border) * inst.opacity * ring;
                        coverage = max(outer - ring * border.a, 0);
                    }
                    break;
                case SHADOW:
                case INSET:
                    coverage = shadow_coverage(v, kind == INSET, p, rx, ry, a, outer, g);
                    break;
                case GLYPH:
                case MASK: {
                    float2 texel = kind == MASK ? p / v.rect.zw * a.zw : local - a.xy;
                    bool scaled = (v.traits & SCALED) != 0;
                    [branch] if ((v.traits & FROM_COLOR_PAGE) != 0) {
                        [branch] if (scaled)
                            beside = slot_color(texel, a);
                        else
                            beside = color_atlas.Load(int3(local, 0));
                        beside *= v.color.a;
                        coverage = 0;
                    } else {
                        [branch] if (scaled)
                            coverage = slot_coverage(texel, a);
                        else
                            coverage = coverage_atlas.Load(int3(local, 0));
                        [branch] if (kind == GLYPH) {
                            coverage = text_contrast.Load(int3(coverage * 255 + 0.5, v.traits >> CONTRAST_SHIFT, 0));
                            // local was a texel. Text isn't turned, and its gradient is in device pixels.
                            local = device;
                            g.x = float2(1, 0);
                            g.y = float2(0, 1);
                        }
                    }
                    break;
                }
                case IMAGE:
                    beside = image_color(v, p, a, g) * v.color.a * outer;
                    coverage = 0;
                    break;
                default:
                    coverage = stroke_coverage(v, kind, p, a, g);
                    break;
            }
        }
        [branch] if (coverage > 0)
            color = fill_color(v, local, device, g) * coverage + beside;
        else
            color = beside;
    }
    [branch] if ((v.traits & CLIPPED) != 0 && color.a > 0)
        color *= clip_coverage(instances[v.index].clip, device);
    return color;
}

struct TwoFactors {
    float4 color : SV_Target0;
    float4 below : SV_Target1;      // what is below gets multiplied by this: D3D11_BLEND_SRC1_COLOR
};

// For DIA_MULTIPLY: color * (1 - below.a) + below * (1 - color.a) + color * below, without reading what is below.
TwoFactors ps_multiply(Varyings v) {
    TwoFactors result;
    result.color = ps_main(v);
    result.below = 1 - result.color.a + result.color;
    return result;
}
