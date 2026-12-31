/* What the engine core (Blood) and the platform layer (C++ on Windows, Objective-C++ on macOS) say to each other.
 *
 * Two directions:
 *  - dia_platform: functions the core calls. Fonts, shaping, texture atlas. One call at a time: font, font_metrics,
 *    shape, image and image_free from any thread, all others from the thread that renders.
 *  - dia_frame: one finished frame, handed to dia_gpu_render. Flat arrays, valid until the core's next frame.
 *
 * Colours are gamma-encoded sRGB, NOT premultiplied, may leave 0..1, and are blended without linearising, like
 * browsers do. Positions are float32, y grows downwards.
 */
#ifndef DIA_GPU_H
#define DIA_GPU_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

/* ---------------------------------------------------------------- text and atlas: core -> platform */

typedef struct dia_font_metrics {   /* fractions of the font size; descent is positive */
  float ascent, descent, line_gap, x_height, cap_height, zero, underline_offset, underline_thickness;
  float typo_ascent, typo_descent;  /* the same two from the OS/2 table; canvases align text by them */
  float average, widest;            /* the advance of "x", and the width of the box around every glyph: how wide a field is */
} dia_font_metrics;

typedef struct dia_glyph {          /* same layout as dom.Glyph */
  uint32_t font, id, at;
  float advance, dx, dy;
} dia_glyph;

typedef struct dia_slot {           /* a rectangle in an atlas texture, in texels */
  uint16_t x, y, w, h;
  int16_t left, top;                /* from the pen position to the bitmap's top left corner, in device pixels, y down */
  uint16_t page;                    /* 0: coverage atlas (R8). 1: colour atlas (RGBA8, premultiplied) */
  uint16_t valid;                   /* dia_valid */
} dia_slot;

enum dia_valid {
  DIA_SLOT_EMPTY = 0,               /* there is nothing to draw, like a space */
  DIA_SLOT_KEPT = 1,                /* valid until atlas_generation changes */
  DIA_SLOT_ONCE = 2,                /* valid for the frame being built. Whoever needs it in the next one asks again */
  DIA_SLOT_FULL = 3                 /* there is no room, not even for one frame, so it can't be drawn. Ask again as well */
};

enum dia_end {
  DIA_END_SMOOTH = 0,               /* the line goes on in nearly the same direction */
  DIA_END_MITER = 1, DIA_END_BEVEL = 2, DIA_END_ROUND = 3,      /* it goes on after a corner */
  DIA_END_BUTT = 4, DIA_END_CAP = 5 /* it ends here; the second one is round */
};
typedef struct dia_piece {          /* a straight piece of a line */
  float x, y;                       /* where it starts, in pixels from the corner of what it may draw into, see below */
  float ux, uy;                     /* its direction, a unit vector */
  float length, half;               /* half: of its width */
  float turn_in, turn_out;          /* how much the line turns at both ends: tan(angle / 2), positive if the outer side is the one
                                     * that (-uy, ux) points to. At DIA_END_BUTT: how slanted the end is, tan(angle) */
  uint32_t ends;                    /* dia_end of the start, and 256 times that of the end */
  uint16_t slot[4];                 /* the part of the slot that it may draw into: x, y, w, h. All of it if w is 0 */
  uint32_t pad;
} dia_piece;

typedef struct dia_platform {
  void* self;
  /* CSS font-family list, UTF-8. Always returns a usable face. The same request always gives the same handle. */
  uint32_t (*font)(void* self, const uint8_t* families, size_t length, float weight, float stretch, uint32_t italic);
  void (*font_metrics)(void* self, uint32_t font, dia_font_metrics* out);
  /* Shapes left to right, unhinted, with font fallback. Returns the number of glyphs; when that is more than
   * capacity nothing was written: call again with room. features: bits of dom.Features. */
  size_t (*shape)(void* self, uint32_t font, float size, uint32_t features, const uint8_t* text, size_t length,
                  dia_glyph* out, size_t capacity);
  /* Finds or rasterises one glyph. size is in device pixels per em. quarter is the horizontal position of the pen
   * between two pixels, in quarters: 0..3. Chromium rounds the pen like this: q = floor(4 * x + 0.5), the whole pixel
   * is floor(q / 4), the quarter q mod 4; the baseline goes to the nearest whole pixel. Not valid above 256 px. */
  void (*glyph_slot)(void* self, uint32_t font, uint32_t glyph, float size, uint32_t quarter, dia_slot* out);
  /* The glyph's outline at 1 px per em, for text that is rotated, very large or used as a path.
   * Verbs: 0 move, 1 line, 2 quadratic, 3 cubic, 4 close. values: x and y of all their points, one after the other, so
   * there are two for each point. Returns the number of verbs and sets value_count; when either is more than its
   * capacity nothing was written: call again with room. */
  size_t (*glyph_outline)(void* self, uint32_t font, uint32_t glyph, uint8_t* verbs, size_t verb_capacity,
                          float* values, size_t value_capacity, size_t* value_count);
  /* Stores w * h bytes of coverage in atlas page 0. There's no room for anything wider than 4096.
   * keep 0: only for the frame being built, for paths that change all the time. Their space is used again after the next
   * begin_frame, so that they never force a cleanup. keep 1: until atlas_generation changes, or for one frame if there
   * is no room to keep it. */
  void (*mask_slot)(void* self, uint32_t w, uint32_t h, const uint8_t* coverage, size_t length, dia_slot* out,
                    uint32_t keep);
  /* A slot for a line, which the platform draws itself: all its pieces, before the next frame. Where they overlap, the larger
   * coverage counts. Otherwise like mask_slot. */
  void (*line_slot)(void* self, uint32_t w, uint32_t h, const dia_piece* pieces, size_t count, dia_slot* out, uint32_t keep);
  /* Goes up whenever old slots have been thrown away. Every slot from before is then invalid, also those that the
   * frame being built already uses: compare before and after building, and start over if it changed. */
  uint32_t (*atlas_generation)(void* self);
  /* Images. Returns a texture number for dia_inst.b[0], 0 if it can't be decoded. The bytes are copied. width and height are
   * those of the texture: smaller than the picture above 16384 pixels a side or 64 million in all. */
  uint32_t (*image)(void* self, const uint8_t* bytes, size_t length, uint32_t* width, uint32_t* height);
  void (*image_free)(void* self, uint32_t texture);
  /* Called before the first slot of a frame is asked for. */
  void (*begin_frame)(void* self);
  /* Where the words of a text end, in bytes, by Unicode's rules (UAX #29): spaces and punctuation are words, too. Returns how
   * many there are; if that's more than capacity nothing was written. 0: this system can't tell. */
  size_t (*words)(void* self, const uint8_t* text, size_t length, uint32_t* out, size_t capacity);
} dia_platform;

/* ---------------------------------------------------------------- one frame: core -> renderer */

enum dia_kind {
  /* Rounded box. Fill: color, or paint when not 0. Border: a = widths top, right, bottom, left, in color2, drawn over
   * the fill, inner corners rounded like CSS. An ellipse is a box whose radii are half its size.
   * Border sides that look different are separate instances, in the order top, right, bottom, left (DIA_SIDE_*).
   * b[0]: 1 when all of them have opaque colours. Then nothing shines through where two of them meet. The fill below
   * them should end halfway through the borders, as in Chromium, or it shines through their soft outer edge. */
  DIA_BOX = 0,
  /* Outer box shadow. rect, rx, ry: the box that casts it. a = offset x, offset y, blur sigma (half of the CSS blur
   * radius), spread. Nothing is drawn inside the box. b[0]: 1 when the box has an opaque fill; the shadow then
   * continues under its soft edge, or the background would shine through between the two. */
  DIA_SHADOW = 1,
  /* Inner shadow of the same box (without its border). a as for DIA_SHADOW. */
  DIA_INSET = 2,
  /* Text. rect is in device pixels and ignores xform. a = x, y, w, h in the atlas. Page 1 when DIA_COLOR_PAGE.
   * If rect is as large as the slot, it is moved to whole pixels. Otherwise the glyph is scaled, with linear sampling.
   * Text that had to be drawn as a path belongs here as well: DIA_MASK doesn't have the contrast of text. */
  DIA_GLYPH = 3,
  /* Path coverage from atlas page 0, filled with color or paint. rect in the space of xform, a as above. Sampled
   * linearly. */
  DIA_MASK = 4,
  /* Image. a = x, y, w, h of the visible part, in texels. b[0]: texture number. b[1]: 1 for nearest sampling. */
  DIA_IMAGE = 5,
  /* Stroked arc. rect[0], rect[1]: centre. a = radius, half thickness, middle angle, half sweep (radians, clockwise
   * from +x). b[0]: 0 butt, 1 round, 2 square caps. */
  DIA_ARC = 6,
  /* Straight stroke from (rect[0], rect[1]) to (rect[2], rect[3]). a[0]: half thickness. b[0]: caps as above. */
  DIA_LINE = 7
};

enum {                              /* flags in dia_inst.kind, above the low 8 bits */
  DIA_DASHED = 1u << 8, DIA_DOTTED = 1u << 9, DIA_DOUBLE = 1u << 10,        /* border style */
  DIA_SIDE_TOP = 1u << 12, DIA_SIDE_RIGHT = 1u << 13, DIA_SIDE_BOTTOM = 1u << 14, DIA_SIDE_LEFT = 1u << 15,
                                    /* draw only these border sides, joined on the corner's diagonal. None set: all. */
  DIA_NO_FILL = 1u << 16,
  DIA_COLOR_PAGE = 1u << 17,
  DIA_NO_AA = 1u << 18              /* hard edges: the box is already aligned to pixels */
};

/* 112 bytes. Drawn in order. */
typedef struct dia_inst {
  float rect[4];                    /* x, y, w, h */
  float a[4], b[4];
  uint16_t rx[4], ry[4];            /* half floats: corner radii, top left, top right, bottom right, bottom left */
  uint16_t color[4], color2[4];     /* half floats */
  uint32_t kind;
  uint32_t xform;                   /* index in xforms: rect's space to device pixels */
  uint32_t clip;                    /* index in clips, 0: none */
  uint32_t paint;                   /* index in paints, 0: use color */
  float opacity;
  uint32_t pad[3];
} dia_inst;

typedef struct dia_xform { float m[6]; float pad[2]; } dia_xform;      /* a b c d e f, as in CSS matrix() */

enum dia_clip_kind { DIA_CLIP_BOX = 0, DIA_CLIP_POLYGON = 1, DIA_CLIP_MASK = 2 };

/* Everything outside is cut off, with smooth edges. A clip also applies all its parents. 96 bytes.
 * Every pixel looks at every point of a polygon, up to 4096 of them. From about 100 on, a mask is faster. */
typedef struct dia_clip {
  float inverse[6];                 /* device pixels to the clip's space */
  uint32_t kind, parent;            /* parent: index, 0: none */
  float rect[4];                    /* box, or the bounds of the polygon or mask */
  uint16_t rx[4], ry[4];
  uint32_t first, count;            /* polygon: range in points. count bit 31: even-odd rule */
  float uv[2];                      /* mask: top left texel in atlas page 0. Same scale as rect */
  float pad[4];
} dia_clip;

enum dia_paint_kind { DIA_LINEAR = 1, DIA_RADIAL = 2, DIA_CONIC = 3 };
enum { DIA_REPEATING = 1, DIA_OKLAB = 2 };  /* DIA_OKLAB: stops are Oklab values, mixed there, then converted */

/* A gradient. Coordinates are in the space of the instance's rect. 64 bytes. */
typedef struct dia_paint {
  uint32_t kind, flags;
  uint32_t first, count;            /* range in stops */
  float p[4];                       /* linear: x0, y0, x1, y1. radial: centre x, y, radius x, y.
                                       conic: centre x, y, start angle in radians (clockwise from up), unused */
  float tile[4];                    /* background-size and position: x, y, w, h of one tile. w 0: not tiled */
  float gap[2];                     /* tile spacing. Negative: this axis doesn't repeat */
  float pad[2];
} dia_paint;

typedef struct dia_stop { float color[4]; float at; float pad[3]; } dia_stop;   /* colour premultiplied by alpha */

enum dia_blend { DIA_NORMAL = 0, DIA_MULTIPLY, DIA_SCREEN, DIA_OVERLAY, DIA_DARKEN, DIA_LIGHTEN, DIA_COLOR_DODGE,
  DIA_COLOR_BURN, DIA_HARD_LIGHT, DIA_SOFT_LIGHT, DIA_DIFFERENCE, DIA_EXCLUSION, DIA_HUE, DIA_SATURATION,
  DIA_COLOR, DIA_LUMINOSITY, DIA_PLUS_LIGHTER,
  DIA_DEST_IN, DIA_DEST_OUT,        /* what is there, times the source's alpha or times (1 - alpha). For mask-image */
  DIA_XOR,                          /* what only one of the two covers */
  DIA_SOURCE_OUT };                 /* the source where nothing is there yet, and nothing where something was */

enum dia_op {
  DIA_DRAW = 0,                     /* instances first .. first + count, each with blend: NORMAL, MULTIPLY, SCREEN,
                                       PLUS_LIGHTER and those from DEST_IN on, whatever is below. The other modes need a
                                       layer. Pixels that no instance touches stay as they are, also with DEST_IN and SOURCE_OUT */
  DIA_PUSH = 1,                     /* start a transparent layer covering bounds; what follows is drawn into it */
  DIA_POP = 2,                      /* blend the layer back: opacity, blend, filters first .. first + count, clip.
                                       DEST_IN and SOURCE_OUT also erase everything outside of the layer and of the clip.
                                       The bounds say how far the filters can reach, which is only a hint */
  DIA_BACKDROP = 3                  /* filter what is already on screen inside bounds and clip (backdrop-filter) */
};

typedef struct dia_cmd {            /* 48 bytes */
  uint32_t op, first, count, blend;
  float bounds[4];                  /* device pixels */
  float opacity;
  uint32_t clip;
  uint32_t pad[2];
} dia_cmd;

enum dia_filter_kind {
  DIA_BLUR = 0, DIA_COLOR_MATRIX = 1, DIA_DROP_SHADOW = 2,
  /* Only as the last filter of a DIA_POP: the layer is a flat sheet seen at an angle (3D transforms in CSS). m[0..8] is a
   * 3x3 matrix, row by row, from device pixels on screen to those the layer was drawn in:
   *   q = m[6] x + m[7] y + m[8],  u = (m[0] x + m[1] y + m[2]) / q,  v = (m[3] x + m[4] y + m[5]) / q
   * Nothing is drawn where q <= 0 (behind the viewer) or outside of the layer. The bounds of the DIA_PUSH are on the sheet, those
   * of the DIA_POP on screen; so are its clip and the damage. The core leaves a transparent pixel around the content,
   * which makes its edges smooth.
   * - Magnified content gets blurry, unless the core draws it larger into the layer and puts that scale into the matrix.
   *   Chromium takes a whole number, at least 1: round(min(m, 1270 / s)). s is the longer side of the element in device
   *   pixels, m the longer side of the box around the pixel in its top left corner, as it appears on screen. But shear makes
   *   that box larger, too: a card at rotateY(80deg) gets four times as many pixels for nothing. The largest stretch at a
   *   corner is a better m.
   * - A DIA_BACKDROP between the two sees only what is on the sheet. For glass that shows the page behind it, put it before
   *   the DIA_PUSH and clip it to the outline of the sheet on screen, as a polygon. Chromium blurs in the plane of the sheet:
   *   sigma times the square root of (area on screen / area of the sheet) looks the same. */
  DIA_SHEET = 3
};

typedef struct dia_filter {         /* 96 bytes */
  uint32_t kind;
  float sigma;                      /* device pixels. The blur of CSS blur() and drop-shadow(), not half of it */
  float dx, dy;
  float m[20];                      /* colour matrix, 4 rows of 5. Drop shadow: m[0..3] is the colour */
} dia_filter;

typedef struct dia_frame {
  uint32_t width, height;           /* device pixels */
  float clear[4];
  const dia_inst* insts;     size_t inst_count;
  const dia_xform* xforms;   size_t xform_count;
  const dia_clip* clips;     size_t clip_count;
  const dia_paint* paints;   size_t paint_count;
  const dia_stop* stops;     size_t stop_count;
  const float* points;       size_t point_count;       /* x, y pairs */
  const dia_cmd* cmds;       size_t cmd_count;
  const dia_filter* filters; size_t filter_count;
  float damage[4];                  /* the part that changed since the last frame, device pixels. w 0: everything.
                                       The renderer adds by itself what filters spread further */
} dia_frame;

#ifdef __cplusplus
}
#endif
#endif
