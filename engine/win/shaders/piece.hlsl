// Draws lines into the coverage atlas, piece by piece. Where pieces overlap, the larger coverage counts, because they are
// blended with "max". So a wide line may cross itself as often as it likes.
// engine/core/vector/pieces.blood makes the pieces. The tests next to it draw them with the same formulas as this file.
#include "common.hlsli"

struct Piece {                  // dia_piece
    float2 from, along;
    float reach, half_width;
    float2 turns;
    uint ends;
    uint2 slot;                 // x, y, w, h: 16 bits each
    uint pad;
};
StructuredBuffer<Piece> pieces : register(t9);

static const uint SMOOTH = 0, MITER = 1, BEVEL = 2, ROUND = 3, BUTT = 4, CAP = 5;       // dia_end

struct Varyings {
    float4 position : SV_Position;
    float4 inside : SV_ClipDistance;            // distances from the four sides of the slot
    nointerpolation float4 way : WAY;           // where it starts in the atlas, and its direction
    nointerpolation float4 shape : SHAPE;       // length, half the width, both turns
    nointerpolation uint2 ends : ENDS;
};

// How far a piece goes on beyond its end, at the distance d from its middle. Inside of curves, both sides are cut, as the
// pen turns with the line. At corners, the inner side isn't cut.
float going_on(uint end, float turn, float d) {
    return end == CAP ? 0 : end == SMOOTH || end == BUTT ? d * turn : max(d * turn, 0);
}

// Room for all of that, at the corners of the quad.
float room(uint end, float turn, float d) {
    return end == CAP ? abs(d) : going_on(end, end == BEVEL || end == ROUND ? clamp(turn, -1, 1) : turn, d);
}

// The same parameters in the same order as vs_main, because they share an input layout.
Varyings vs_piece(uint vertex : SV_VertexID, uint index : INDEX) {
    Piece piece = pieces[index];
    float4 slot = float4(piece.slot.x & 0xffff, piece.slot.x >> 16, piece.slot.y & 0xffff, piece.slot.y >> 16);
    uint2 ends = uint2(piece.ends & 0xff, piece.ends >> 8);
    float d = (vertex & 1 ? 1 : -1) * (piece.half_width + 1);
    float from = -room(ends.x, piece.turns.x, d), to = piece.reach + room(ends.y, piece.turns.y, d);
    float t = vertex >> 1 ? max(from, to) + 1 : min(from, to) - 1;
    float2 start = slot.xy + piece.from, at = start + t * piece.along + d * float2(-piece.along.y, piece.along.x);

    Varyings v;
    v.position = to_clip_space(at);
    v.inside = float4(at - slot.xy, slot.xy + slot.zw - at);
    v.way = float4(start, piece.along);
    v.shape = float4(piece.reach, piece.half_width, piece.turns);
    v.ends = ends;
    return v;
}

// The share of a pixel on the inner side of a line, `inside` pixels from the pixel's centre. across: a unit vector.
float half_plane(float inside, float2 across) {
    float2 n = abs(across);
    float low = min(n.x, n.y), high = max(n.x, n.y), distance = abs(inside);
    float rest = max((high + low) / 2 - distance, 0);
    float share = distance < (high - low) / 2 ? 0.5 + distance / high : 1 - rest * rest / max(2 * high * low, 1e-6);
    return inside < 0 ? 1 - share : share;
}

// What two lines through the same pixel leave of it together. cosine: of the angle between their normals.
float left_by_both(float a, float b, float cosine) {
    return lerp(a * b, cosine > 0 ? min(a, b) : max(a + b - 1, 0), abs(cosine));
}

float disc(float radius, float2 at) {
    float distance = max(length(at), 1e-4);
    return half_plane(radius - distance, at / distance) + half_plane(radius + distance, at / distance) - 1;
}

// The end itself, `inside` pixels away along the piece. Joints reach a quarter of a pixel further, so that no seam shows.
float end_line(uint end, bool crossed, float inside, float turn, float2 outwards) {
    if (end == CAP)
        return 1;
    if (end != BUTT || crossed)
        return saturate(1 + inside * 4);
    float cosine = rsqrt(1 + turn * turn);
    return half_plane(inside * cosine, (outwards + float2(outwards.y, -outwards.x) * turn) * cosine);
}

// Another line cuts off the outer corner: the edge of the next piece, or the bevel.
float cut_corner(float coverage, float half_width, uint end, float turn, float beyond, float d, float2 outwards, float2 across) {
    if (end != MITER && end != BEVEL)
        return coverage;
    float side = turn < 0 ? -1 : 1;
    float cosine = rsqrt(1 + turn * turn), sine = abs(turn) * cosine, near = half_width * cosine;
    if (end == MITER) {
        near = half_width;
        sine = 2 * sine * cosine;
        cosine = 2 * cosine * cosine - 1;
    }
    float other = half_plane(near - d * side * cosine - beyond * sine, across * side * cosine + outwards * sine);
    return left_by_both(coverage, other, cosine);
}

float ps_piece(Varyings v) : SV_Target {
    float2 at = v.position.xy - v.way.xy, along = v.way.zw, across = float2(-along.y, along.x);
    float reach = v.shape.x, half_width = v.shape.y, t = dot(at, along), d = dot(at, across);
    float2 turns = v.shape.zw;
    float coverage = half_plane(half_width + d, across) + half_plane(half_width - d, across) - 1;
    if (t < 0 && (v.ends.x == CAP || (v.ends.x == ROUND && d * turns.x > 0)))
        coverage = disc(half_width, at);
    if (t > reach && (v.ends.y == CAP || (v.ends.y == ROUND && d * turns.y > 0)))
        coverage = disc(half_width, at - along * reach);

    // Where the line turns so tightly that both ends cross on its inner side, it's what is between them all the same.
    float from = -going_on(v.ends.x, turns.x, d), to = reach + going_on(v.ends.y, turns.y, d);
    float first = end_line(v.ends.x, from > to, t - min(from, to), -turns.x, -along);
    float last = end_line(v.ends.y, from > to, max(from, to) - t, turns.y, along);
    coverage *= max(first + last - 1, 0);
    coverage = cut_corner(coverage, half_width, v.ends.x, turns.x, -t, d, -along, across);
    return cut_corner(coverage, half_width, v.ends.y, turns.y, t - reach, d, along, across);
}
