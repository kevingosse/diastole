/* What a UI's script tells the engine: a list of 32-bit words and one block of UTF-8 text.
 *
 * "text" below is two words, offset and length in the text block. "f" is a float's bits. Node numbers are chosen by the
 * script, starting at 2; 1 is the root and 0 means none. They are reused as soon as a node is removed.
 * engine/core/engine/commands.blood reads this list and repeats these numbers.
 */
#ifndef DIA_SCRIPT_H
#define DIA_SCRIPT_H

enum dia_command {
  DIA_C_ELEMENT = 1,        /* node, parent, before (0: last), name text */
  DIA_C_TEXT = 2,           /* node, parent, before, text */
  DIA_C_MOVE = 3,           /* node, parent, before */
  DIA_C_REMOVE = 4,         /* node, with everything inside */
  DIA_C_SET = 5,            /* node, name text, value text */
  DIA_C_UNSET = 6,          /* node, name text */
  DIA_C_DATA = 7,           /* text node, text */
  DIA_C_WANTS = 8,          /* groups of events anybody listens to, see dia_group */
  DIA_C_OBSERVE = 9,        /* node: report its size and scroll position when they change */
  DIA_C_ANIMATE = 10,       /* node, animation, start f64 in ms (2 words, low first), duration f, count, then count texts:
                               the declarations of each keyframe. Linear, and the last one stays until it's cancelled */
  DIA_C_CANCEL = 11,        /* node, animation */
  DIA_C_FINISH_ALL = 12,    /* every animation that has an end jumps there */
  DIA_C_SCROLL = 13,        /* node, x f, y f (NaN: leave), smooth (1 yes, 2 no, 0 as scroll-behavior says) */
  DIA_C_REVEAL = 14,        /* node, where (0 start, 1 centre, 2 end, 3 nearest, and four times the same for the horizontal), smooth: scroll it into view */
  DIA_C_FOCUS = 15,         /* node, 1 to leave the scroll positions alone */
  DIA_C_BLUR = 16,          /* node */
  DIA_C_SELECT = 17,        /* node, start, end (-1: the end) in UTF-16 units */
  DIA_C_CAPTURE = 18,       /* node that gets all pointer events, 0 to stop */
  DIA_C_CANVAS = 19,        /* node, number of words, first byte and length of its part of the text block, then the words:
                               its new content, see dia_canvas_op. Texts in there count from the start of that part */
  DIA_C_ANSWER = 20         /* event number, 1 if what usually happens may happen. The script is done with that event */
};

enum dia_group {
  DIA_G_DOWN = 1, DIA_G_MOVE = 2, DIA_G_UP = 4, DIA_G_WHEEL = 8, DIA_G_KEY = 16, DIA_G_SCROLL = 32, DIA_G_FOCUS = 64,
  DIA_G_MOTION = 128, DIA_G_EDIT = 256
};

/* The canvas 2D API, one operation per call. Same meaning and units as in browsers. */
enum dia_canvas_op {
  DIA_V_SAVE = 1, DIA_V_RESTORE = 2,
  DIA_V_TRANSFORM = 3,      /* a b c d e f: multiplies */
  DIA_V_SET_TRANSFORM = 4,  /* a b c d e f */
  DIA_V_ALPHA = 5,          /* f */
  DIA_V_BLEND = 6,          /* number of a dia_blend, or 100: destination-out */
  DIA_V_FILL_COLOR = 7, DIA_V_STROKE_COLOR = 8,         /* text */
  DIA_V_FILL_GRADIENT = 9, DIA_V_STROKE_GRADIENT = 10,  /* kind (dia_paint_kind), 6 f, count, then count times: f, text.
                               linear: x0 y0 x1 y1 0 0. radial: x0 y0 r0 x1 y1 r1. conic: angle x y 0 0 0 */
  DIA_V_LINE_WIDTH = 11, DIA_V_CAP = 12, DIA_V_JOIN = 13, DIA_V_MITER = 14,   /* f, 0 butt 1 round 2 square, 0 miter 1 round 2 bevel, f */
  DIA_V_DASH = 15,          /* count, then f each */
  DIA_V_DASH_OFFSET = 16,   /* f */
  DIA_V_SHADOW = 17,        /* blur f, x f, y f, colour text */
  DIA_V_FONT = 18,          /* CSS font text, letter spacing text */
  DIA_V_ALIGN = 19,         /* 0 left or start, 1 centre, 2 right or end */
  DIA_V_BASELINE = 20,      /* 0 alphabetic, 1 top, 2 middle, 3 bottom, 4 hanging, 5 ideographic */
  DIA_V_CLEAR_RECT = 21, DIA_V_FILL_RECT = 22, DIA_V_STROKE_RECT = 23,        /* x y w h */
  DIA_V_FILL_TEXT = 24, DIA_V_STROKE_TEXT = 25,         /* text, x, y, max width (0: none) */
  DIA_V_FILL = 26,          /* 0 nonzero, 1 even-odd */
  DIA_V_STROKE = 27,
  DIA_V_CLIP = 28,          /* rule */
  DIA_V_WITH_PATH = 29,     /* word count, then path operations: used by the next fill, stroke or clip instead of the
                               current path */
  /* path operations */
  DIA_V_BEGIN = 40, DIA_V_CLOSE = 41, DIA_V_MOVE = 42, DIA_V_LINE = 43,
  DIA_V_QUAD = 44, DIA_V_CUBIC = 45,                    /* 4 f, 6 f */
  DIA_V_ARC = 46,           /* x y radius start end, 1 when counterclockwise */
  DIA_V_ARC_TO = 47,        /* x1 y1 x2 y2 radius */
  DIA_V_ELLIPSE = 48,       /* x y rx ry rotation start end, 1 when counterclockwise */
  DIA_V_RECT = 49,          /* x y w h */
  DIA_V_ROUND_RECT = 50,    /* x y w h, radii top left, top right, bottom right, bottom left */
  DIA_V_SVG = 51            /* path data text */
};
#endif
