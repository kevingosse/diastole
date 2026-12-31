/* The engine core, written in Blood (engine/core): one document with its styles, layout, animations, input and painting.
 * It knows no operating system. Everything it needs comes through dia_host.
 *
 * An engine is a number, 0 if it couldn't be made. Calls may come from any thread, but only one at a time.
 * Texts are UTF-8 with a length. Functions that fill a text return its length; if that's more than the capacity, nothing
 * was written. Times are in ms, on the clock that the script uses.
 *
 * engine/core/engine/c_api.blood implements this file. Its structs mirror platform.blood, events.blood and pointer.blood.
 */
#ifndef DIA_ENGINE_H
#define DIA_ENGINE_H
#include "dia_gpu.h"
#ifdef __cplusplus
extern "C" {
#endif

/* ---------------------------------------------------------------- what comes out */

/* dia_frame without its lists. damage: w 0 means everything. page: the colour of the lowest box that fills the window,
 * alpha 0 without one. It's a good dia_frame.clear, because that shows for a moment when a window grows. */
typedef struct dia_frame_head { uint32_t width, height; float damage[4], page[4]; } dia_frame_head;

enum dia_report_kind {
  DIA_R_POINTER = 0, DIA_R_KEY = 1, DIA_R_PRESS = 2, DIA_R_FOCUS = 3, DIA_R_EDITED = 4, DIA_R_SUBMIT = 5, DIA_R_SCROLLED = 6,
  DIA_R_MOTION = 7, DIA_R_RESIZED = 8,
  DIA_R_ACTIVE = 9,                 /* the window got the keyboard (from is 1) or lost it; target has the focus in it */
  DIA_R_REACHED = 10,               /* the script has been told everything up to a dia_engine_after_input */
  DIA_R_SELECTED = 11,              /* the caret moved, or something was selected, while the text stayed the same */
  DIA_R_COPY = 20,                  /* put text on the clipboard */
  DIA_R_PASTE = 21,                 /* call dia_engine_text with what is on it */
  DIA_R_DRAG = 22,                  /* the window should move with the mouse from now on */
  DIA_R_MAXIMIZE = 23               /* after a double click there: change between maximized and not */
};
enum { DIA_RF_TOUCH = 1, DIA_RF_REPEAT = 2, DIA_RF_CHECKED = 4, DIA_RF_FINAL = 8 };

/* Something the script or the window should know. */
typedef struct dia_report {
  uint32_t kind;
  uint32_t target;                  /* the script's number of the node */
  uint32_t number;                  /* not 0: what comes next waits for DIA_C_ANSWER with this number */
  uint32_t what;                    /* pointer: dia_pointer_kind. key: 0 down, 1 up.
                                       motion: 0 start, 1 iteration, 2 end of an animation, 3 more for a transition */
  float x, y, dx, dy;               /* CSS px. scrolled: the new position. motion: x is the elapsed time in seconds */
  int32_t button;
  uint32_t buttons, mods, clicks, flags;
  uint32_t text, text_len;          /* ranges in the text block. key: name and code. edited: value and what was typed */
  uint32_t code, code_len;
  int32_t start, end;               /* edited, selected: the selection in UTF-16 units */
  uint32_t from;                    /* focus: what had it before */
  float w, h, outer_w, outer_h;     /* resized: clientWidth and so on, whole px. The content box is in x and y, exactly */
} dia_report;

typedef struct dia_host {
  dia_platform platform;
  void* self;                       /* for the functions below */
  /* An image of the UI's package or a data URL: its texture, 0 if there is none, and its size in px. */
  uint32_t (*picture)(void* self, const uint8_t* url, size_t length, float* width, float* height);
  /* A finished frame, in the middle of dia_engine_frame. The lists are those of dia_frame. */
  void (*draw)(void* self, const dia_frame_head* head, const dia_inst* insts, size_t inst_count, const dia_xform* xforms, size_t xform_count,
               const dia_clip* clips, size_t clip_count, const dia_paint* paints, size_t paint_count, const dia_stop* stops, size_t stop_count,
               const float* points, size_t point_count, const dia_cmd* cmds, size_t cmd_count, const dia_filter* filters, size_t filter_count);
  /* In the middle of dia_engine_reports. */
  void (*reports)(void* self, const dia_report* list, size_t count, const uint8_t* text, size_t length);
} dia_host;

/* ---------------------------------------------------------------- what goes in */

enum { DIA_MEDIA_DARK = 1, DIA_MEDIA_REDUCED_MOTION = 2, DIA_MEDIA_NO_HOVER = 4 };
enum { DIA_MOD_CTRL = 1, DIA_MOD_SHIFT = 2, DIA_MOD_ALT = 4, DIA_MOD_META = 8 };
enum dia_pointer_kind { DIA_P_MOVE = 0, DIA_P_DOWN = 1, DIA_P_UP = 2, DIA_P_CANCEL = 3, DIA_P_LEAVE = 4, DIA_P_WHEEL = 5 };

typedef struct dia_pointer {
  uint32_t what;                    /* dia_pointer_kind */
  float x, y;                       /* device pixels */
  float dx, dy;                     /* wheel, CSS px */
  int32_t button;                   /* 0 left, 1 middle, 2 right */
  uint32_t buttons;                 /* held down: 1 left, 2 right, 4 middle */
  uint32_t mods, flags;             /* flags: DIA_RF_TOUCH for a finger, or a wheel that reports single pixels */
} dia_pointer;

/* The host's struct is copied. css: the UI's style sheet. width, height: CSS px. mac: 1 for the shortcuts of macOS. */
uint64_t dia_engine_new(const dia_host* host, const uint8_t* css, size_t length, float width, float height, float scale, uint32_t media, uint32_t mac);
void dia_engine_free(uint64_t engine);

/* What a script wrote, see dia_script.h. Returns 1 if the script has answered what may happen: call dia_engine_reports
 * then, or it hears of what did happen, and of input that has waited, only after the next frame. */
uint32_t dia_engine_apply(uint64_t engine, const uint32_t* words, size_t count, const uint8_t* text, size_t length);
void dia_engine_resize(uint64_t engine, float width, float height, float scale);
void dia_engine_media(uint64_t engine, uint32_t media);
/* Whether the window has the keyboard. */
void dia_engine_active(uint64_t engine, uint32_t on);

/* Brings everything up to date for this time, and calls draw if the picture changed. */
enum { DIA_FRAME_CHANGED = 1, DIA_FRAME_CONTINUES = 2 /* something is moving: call it again for the next frame */ };
uint32_t dia_engine_frame(uint64_t engine, double now);
/* The next frame counts as changed everywhere. */
void dia_engine_redraw(uint64_t engine);
/* When a frame is due although nothing moves, for the blinking caret. 0: never. */
double dia_engine_next_blink(uint64_t engine);

/* Input that comes while the script is being asked about something earlier waits for the answer. */
void dia_engine_pointer(uint64_t engine, const dia_pointer* input, double now);
/* name and code as in KeyboardEvent. */
void dia_engine_key(uint64_t engine, uint32_t up, const uint8_t* name, size_t name_length, const uint8_t* code, size_t code_length, uint32_t flags, uint32_t mods);
/* Text that was typed or pasted. */
void dia_engine_text(uint64_t engine, const uint8_t* text, size_t length);
/* What an input method is working on, with the caret in UTF-16 units. dia_engine_text delivers the result. */
void dia_engine_compose(uint64_t engine, const uint8_t* text, size_t length, uint32_t caret);
/* Input waits while the script decides about something that came before. This waits along, and then DIA_R_REACHED comes. */
void dia_engine_after_input(uint64_t engine);

/* Calls reports with everything since the last time. */
void dia_engine_reports(uint64_t engine);

/* ---------------------------------------------------------------- questions */

/* The CSS cursor keyword under the pointer. */
size_t dia_engine_cursor(uint64_t engine, uint8_t* out, size_t capacity);
/* The text of `title` under the pointer, after the number of its element and a space. Empty if there's none. */
size_t dia_engine_tip(uint64_t engine, uint8_t* out, size_t capacity);
/* Where the caret is, in device pixels: x, y, width, height. Returns 0 without a focused text field. */
uint32_t dia_engine_caret(uint64_t engine, float* out, size_t capacity);
/* The 14 numbers of Measured in engine/script/script.h. Returns 0 if there is no such node. */
uint32_t dia_engine_measure(uint64_t engine, uint32_t node, float* out, size_t capacity);
size_t dia_engine_style(uint64_t engine, uint32_t node, const uint8_t* property, size_t length, uint8_t* out, size_t capacity);
/* measureText: width, ink above and below the baseline, the font's ascent and descent. */
void dia_engine_text_size(uint64_t engine, const uint8_t* font, size_t font_length, const uint8_t* spacing, size_t spacing_length, const uint8_t* text, size_t length, float* out, size_t capacity);
float dia_engine_path_length(uint64_t engine, uint32_t node);
/* The first element that lacks something in the last frame because the graphics side had no room (DIA_SLOT_FULL), as a
 * selector would name it. Empty if nothing is missing, or nobody knows where. */
size_t dia_engine_lacking(uint64_t engine, uint8_t* out, size_t capacity);
/* How many things the last frame drew. */
uint32_t dia_engine_marks(uint64_t engine);
/* JSON: {"scrolled": [[node, top, left]], "focused": node} */
size_t dia_engine_state(uint64_t engine, uint8_t* out, size_t capacity);

#ifdef __cplusplus
}
#endif
#endif
