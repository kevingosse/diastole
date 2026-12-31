#include "canvas.h"

#include <bit>
#include <cmath>
#include <map>
#include <memory>
#include <mutex>
#include <span>
#include <unordered_map>

#include "../include/dia_script.h"
#include "script.h"

namespace dia::engine {

void Commands::put(float value) { words.push_back(std::bit_cast<uint32_t>(value)); }

void Commands::put_text(std::string_view value) {
  words.push_back(uint32_t(text.size()));
  words.push_back(uint32_t(value.size()));
  text.append(value);
}

bool Commands::put(JSContext* ctx, JSValueConst value) {
  size_t length;
  const char* chars = JS_ToCStringLen(ctx, &length, value);
  if (!chars) return false;
  const size_t at = text.size();
  put_text({chars, length});
  JS_FreeCString(ctx, chars);
  // Half a surrogate pair comes out as bytes that aren't UTF-8.
  for (size_t i = at; i + 1 < text.size(); i++) {
    if (uint8_t(text[i]) == 0xED && uint8_t(text[i + 1]) >= 0xA0) text.replace(i, 3, "\xEF\xBF\xBD");
  }
  return true;
}

namespace {

JSClassID context_class, gradient_class, path_class;

struct Gradient {
  uint32_t kind;
  float p[6];
  struct Stop { float at; std::string color; };
  std::vector<Stop> stops;
};

/// Path operations with their numbers in place. Text (SVG path data) is kept aside, because its place in the text block
/// is only known when the path is used.
struct Path {
  struct Piece { std::vector<uint32_t> words; std::string svg; };
  std::vector<Piece> pieces;
};

/// What the getters return. The engine keeps the same stack on its side.
struct State {
  JSValue fill = JS_UNDEFINED, stroke = JS_UNDEFINED;
  std::string fill_text = "#000000", stroke_text = "#000000", shadow_color = "rgba(0, 0, 0, 0)", font = "10px sans-serif", spacing = "0px";
  double alpha = 1, width = 1, miter = 10, dash_offset = 0, shadow_blur = 0, shadow_x = 0, shadow_y = 0;
  uint32_t cap = 0, join = 0, align = 0, baseline = 0, blend = 0;
  std::vector<float> dash;
};

struct Context {
  /// The operations so far. They wait here until the canvas is finished, because a UI may change or measure other elements
  /// in the middle of drawing. The places of texts count from the start of this block's text.
  Commands drawn;
  /// What every canvas shows.
  std::unordered_map<uint32_t, Commands> shown;
  Commands* finished;
  ScriptHost* host;
  JSValue object = JS_UNDEFINED;
  bool active = false;
  uint32_t node = 0;
  State now;
  std::vector<State> saved;
  std::map<std::string, TextSize, std::less<>> sizes;
};

struct Shared { Context context; };
Shared* shared(JSContext* ctx) { return static_cast<Shared*>(JS_GetContextOpaque(ctx)); }

/// The context while a canvas is being drawn. A UI may keep `g` and use it later: that does nothing.
Context* drawing(JSValueConst self) {
  auto* c = static_cast<Context*>(JS_GetOpaque(self, context_class));
  return c && c->active ? c : nullptr;
}

/// Reads up to N numbers. Missing and invalid ones are NaN.
template <int N>
struct Numbers {
  float v[N];
  bool finite = true;
  Numbers(JSContext* ctx, int argc, JSValueConst* argv) {
    for (int i = 0; i < N; i++) {
      double d = NAN;
      if (i < argc) JS_ToFloat64(ctx, &d, argv[i]);
      v[i] = float(d);
      if (!std::isfinite(v[i])) finite = false;
    }
  }
};

// ---------------------------------------------------------------- paths: the same functions for contexts and Path2D

std::vector<uint32_t>* path_words(JSValueConst self) {
  JSClassID id;
  void* p = JS_GetAnyOpaque(self, &id);
  if (id == context_class) return static_cast<Context*>(p)->active ? &static_cast<Context*>(p)->drawn.words : nullptr;
  if (id != path_class) return nullptr;
  auto& pieces = static_cast<Path*>(p)->pieces;
  if (pieces.empty() || !pieces.back().svg.empty()) pieces.emplace_back();
  return &pieces.back().words;
}

/// moveTo, lineTo, quadraticCurveTo, bezierCurveTo, rect, arcTo: N numbers. Anything not finite is ignored.
template <int N>
JSValue path_op(JSContext* ctx, JSValueConst self, int argc, JSValueConst* argv, int op) {
  const Numbers<N> n(ctx, argc, argv);
  auto* words = path_words(self);
  if (!words || !n.finite) return JS_UNDEFINED;
  words->push_back(uint32_t(op));
  for (float v : n.v) words->push_back(std::bit_cast<uint32_t>(v));
  return JS_UNDEFINED;
}
JSValue path_close(JSContext*, JSValueConst self, int, JSValueConst*, int op) {
  if (auto* words = path_words(self)) words->push_back(uint32_t(op));
  return JS_UNDEFINED;
}
/// arc and ellipse: N numbers, then the direction.
template <int N>
JSValue path_arc(JSContext* ctx, JSValueConst self, int argc, JSValueConst* argv, int op) {
  const Numbers<N> n(ctx, argc, argv);
  auto* words = path_words(self);
  if (!words || !n.finite) return JS_UNDEFINED;
  if (n.v[2] < 0 || (N == 7 && n.v[3] < 0)) return JS_ThrowRangeError(ctx, "the radius is negative");
  words->push_back(uint32_t(op));
  for (float v : n.v) words->push_back(std::bit_cast<uint32_t>(v));
  words->push_back(argc > N && JS_ToBool(ctx, argv[N]) == 1);
  return JS_UNDEFINED;
}
JSValue path_round_rect(JSContext* ctx, JSValueConst self, int argc, JSValueConst* argv) {
  const Numbers<4> n(ctx, argc, argv);
  float given[4] = {0, 0, 0, 0};
  int count = 1;
  if (argc > 4 && JS_IsArray(argv[4])) {
    count = 0;
    for (uint32_t i = 0; i < 4; i++) {
      JSValue item = JS_GetPropertyUint32(ctx, argv[4], i);
      double d;
      if (!JS_IsUndefined(item) && JS_ToFloat64(ctx, &d, item) == 0) given[count++] = float(d);
      JS_FreeValue(ctx, item);
    }
  } else if (argc > 4) {
    double d = 0;
    JS_ToFloat64(ctx, &d, argv[4]);
    given[0] = float(d);
  }
  auto* words = path_words(self);
  if (!words || !n.finite) return JS_UNDEFINED;
  // As in CSS: one for all; two for the diagonals; three with top right and bottom left the same; or all four.
  const float radii[4] = {given[0], given[count > 1 ? 1 : 0], given[count > 2 ? 2 : 0], given[count > 3 ? 3 : count > 1 ? 1 : 0]};
  words->push_back(DIA_V_ROUND_RECT);
  for (float v : n.v) words->push_back(std::bit_cast<uint32_t>(v));
  for (float v : radii) words->push_back(std::bit_cast<uint32_t>(std::isfinite(v) && v > 0 ? v : 0.0f));
  return JS_UNDEFINED;
}

#define PATH_FUNCTIONS                                                                                          \
  JS_CFUNC_MAGIC_DEF("moveTo", 2, path_op<2>, DIA_V_MOVE), JS_CFUNC_MAGIC_DEF("lineTo", 2, path_op<2>, DIA_V_LINE), \
      JS_CFUNC_MAGIC_DEF("quadraticCurveTo", 4, path_op<4>, DIA_V_QUAD),                                        \
      JS_CFUNC_MAGIC_DEF("bezierCurveTo", 6, path_op<6>, DIA_V_CUBIC),                                          \
      JS_CFUNC_MAGIC_DEF("rect", 4, path_op<4>, DIA_V_RECT), JS_CFUNC_MAGIC_DEF("arcTo", 5, path_op<5>, DIA_V_ARC_TO), \
      JS_CFUNC_MAGIC_DEF("arc", 5, path_arc<5>, DIA_V_ARC), JS_CFUNC_MAGIC_DEF("ellipse", 7, path_arc<7>, DIA_V_ELLIPSE), \
      JS_CFUNC_MAGIC_DEF("closePath", 0, path_close, DIA_V_CLOSE), JS_CFUNC_DEF("roundRect", 4, path_round_rect)

JSValue path_new(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
  auto path = std::make_unique<Path>();
  if (argc > 0 && !JS_IsUndefined(argv[0])) {
    if (auto* other = static_cast<Path*>(JS_GetOpaque(argv[0], path_class))) *path = *other;
    else {
      const char* d = JS_ToCString(ctx, argv[0]);
      if (!d) return JS_EXCEPTION;
      path->pieces.push_back({{}, d});
      JS_FreeCString(ctx, d);
    }
  }
  JSValue object = JS_NewObjectClass(ctx, path_class);
  JS_SetOpaque(object, path.release());
  return object;
}
JSValue path_add(JSContext* ctx, JSValueConst self, int argc, JSValueConst* argv) {
  auto* to = static_cast<Path*>(JS_GetOpaque(self, path_class));
  auto* from = argc > 0 ? static_cast<Path*>(JS_GetOpaque(argv[0], path_class)) : nullptr;
  if (!to || !from) return JS_ThrowTypeError(ctx, "addPath needs a Path2D");
  const auto pieces = from->pieces;  // it may be the same path
  to->pieces.insert(to->pieces.end(), pieces.begin(), pieces.end());
  return JS_UNDEFINED;
}
const JSCFunctionListEntry path_functions[] = {PATH_FUNCTIONS, JS_CFUNC_DEF("addPath", 1, path_add)};

// ---------------------------------------------------------------- drawing

/// fill, stroke and clip take an optional Path2D, then an optional rule.
JSValue draw_path(JSContext* ctx, JSValueConst self, int argc, JSValueConst* argv, int op) {
  Context* c = drawing(self);
  if (!c) return JS_UNDEFINED;
  auto* path = argc > 0 ? static_cast<Path*>(JS_GetOpaque(argv[0], path_class)) : nullptr;
  if (path) {
    c->drawn.put(uint32_t(DIA_V_WITH_PATH));
    const size_t count_at = c->drawn.words.size();
    c->drawn.put(0u);
    for (const auto& piece : path->pieces) {
      if (!piece.svg.empty()) {
        c->drawn.put(uint32_t(DIA_V_SVG));
        c->drawn.put_text(piece.svg);
      }
      c->drawn.words.insert(c->drawn.words.end(), piece.words.begin(), piece.words.end());
    }
    c->drawn.words[count_at] = uint32_t(c->drawn.words.size() - count_at - 1);
  }
  c->drawn.put(uint32_t(op));
  if (op == DIA_V_STROKE) return JS_UNDEFINED;
  uint32_t rule = 0;
  if (const int at = path ? 1 : 0; at < argc && JS_IsString(argv[at])) {
    const char* name = JS_ToCString(ctx, argv[at]);
    rule = std::string_view(name) == "evenodd";
    JS_FreeCString(ctx, name);
  }
  c->drawn.put(rule);
  return JS_UNDEFINED;
}

template <int N>
JSValue context_op(JSContext* ctx, JSValueConst self, int argc, JSValueConst* argv, int op) {
  const Numbers<N ? N : 1> n(ctx, argc, argv);
  Context* c = drawing(self);
  if (!c || (N && !n.finite)) return JS_UNDEFINED;
  c->drawn.put(uint32_t(op));
  for (int i = 0; i < N; i++) c->drawn.put(n.v[i]);
  return JS_UNDEFINED;
}

void put_matrix(Context* c, uint32_t op, float a, float b, float cc, float d, float e, float f) {
  c->drawn.put(op);
  for (float v : {a, b, cc, d, e, f}) c->drawn.put(v);
}
JSValue translate(JSContext* ctx, JSValueConst self, int argc, JSValueConst* argv) {
  const Numbers<2> n(ctx, argc, argv);
  if (Context* c = drawing(self); c && n.finite) put_matrix(c, DIA_V_TRANSFORM, 1, 0, 0, 1, n.v[0], n.v[1]);
  return JS_UNDEFINED;
}
JSValue scale(JSContext* ctx, JSValueConst self, int argc, JSValueConst* argv) {
  const Numbers<2> n(ctx, argc, argv);
  if (Context* c = drawing(self); c && n.finite) put_matrix(c, DIA_V_TRANSFORM, n.v[0], 0, 0, n.v[1], 0, 0);
  return JS_UNDEFINED;
}
JSValue rotate(JSContext* ctx, JSValueConst self, int argc, JSValueConst* argv) {
  const Numbers<1> n(ctx, argc, argv);
  if (Context* c = drawing(self); c && n.finite) put_matrix(c, DIA_V_TRANSFORM, std::cos(n.v[0]), std::sin(n.v[0]), -std::sin(n.v[0]), std::cos(n.v[0]), 0, 0);
  return JS_UNDEFINED;
}
JSValue reset_transform(JSContext*, JSValueConst self, int, JSValueConst*) {
  if (Context* c = drawing(self)) put_matrix(c, DIA_V_SET_TRANSFORM, 1, 0, 0, 1, 0, 0);
  return JS_UNDEFINED;
}

void copy_state(JSContext* ctx, State& s) { s.fill = JS_DupValue(ctx, s.fill); s.stroke = JS_DupValue(ctx, s.stroke); }
void free_state(JSContext* ctx, State& s) { JS_FreeValue(ctx, s.fill); JS_FreeValue(ctx, s.stroke); s.fill = s.stroke = JS_UNDEFINED; }

JSValue save(JSContext* ctx, JSValueConst self, int, JSValueConst*) {
  Context* c = drawing(self);
  if (!c || c->saved.size() > 256) return JS_UNDEFINED;
  c->saved.push_back(c->now);
  copy_state(ctx, c->saved.back());
  c->drawn.put(uint32_t(DIA_V_SAVE));
  return JS_UNDEFINED;
}
JSValue restore(JSContext* ctx, JSValueConst self, int, JSValueConst*) {
  Context* c = drawing(self);
  if (!c || c->saved.empty()) return JS_UNDEFINED;
  free_state(ctx, c->now);
  c->now = std::move(c->saved.back());
  c->saved.pop_back();
  c->drawn.put(uint32_t(DIA_V_RESTORE));
  return JS_UNDEFINED;
}

JSValue draw_text(JSContext* ctx, JSValueConst self, int argc, JSValueConst* argv, int op) {
  const Numbers<2> n(ctx, argc - 1, argv + 1);
  Context* c = drawing(self);
  if (!c || argc < 3 || !n.finite) return JS_UNDEFINED;
  double most = 0;
  if (argc > 3 && !JS_IsUndefined(argv[3])) JS_ToFloat64(ctx, &most, argv[3]);
  c->drawn.put(uint32_t(op));
  if (!c->drawn.put(ctx, argv[0])) return JS_EXCEPTION;
  c->drawn.put(n.v[0]);
  c->drawn.put(n.v[1]);
  c->drawn.put(std::isfinite(most) && most > 0 ? float(most) : 0.0f);
  return JS_UNDEFINED;
}
JSValue measure_text(JSContext* ctx, JSValueConst self, int argc, JSValueConst* argv) {
  auto* c = static_cast<Context*>(JS_GetOpaque(self, context_class));
  const char* text = JS_ToCString(ctx, argc > 0 ? argv[0] : JS_UNDEFINED);
  if (!text) return JS_EXCEPTION;
  std::string key = c->now.font + '\n' + c->now.spacing + '\n' + text;
  auto found = c->sizes.find(key);
  if (found == c->sizes.end()) {
    if (c->sizes.size() > 2000) c->sizes.clear();
    found = c->sizes.emplace(std::move(key), c->host->text_size(c->now.font, c->now.spacing, text)).first;
  }
  JS_FreeCString(ctx, text);
  const TextSize& s = found->second;
  JSValue result = JS_NewObject(ctx);
  const auto set = [&](const char* name, float value) { JS_SetPropertyStr(ctx, result, name, JS_NewFloat64(ctx, value)); };
  set("width", s.width);
  set("actualBoundingBoxAscent", s.ascent);
  set("actualBoundingBoxDescent", s.descent);
  set("fontBoundingBoxAscent", s.font_ascent);
  set("fontBoundingBoxDescent", s.font_descent);
  return result;
}

// ---------------------------------------------------------------- colours and gradients

JSValue new_gradient(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv, int kind) {
  auto g = std::make_unique<Gradient>();
  g->kind = uint32_t(kind);
  const Numbers<6> n(ctx, argc, argv);
  for (int i = 0; i < 6; i++) g->p[i] = std::isfinite(n.v[i]) ? n.v[i] : 0;
  JSValue object = JS_NewObjectClass(ctx, gradient_class);
  JS_SetOpaque(object, g.release());
  return object;
}
JSValue add_stop(JSContext* ctx, JSValueConst self, int argc, JSValueConst* argv) {
  auto* g = static_cast<Gradient*>(JS_GetOpaque(self, gradient_class));
  double at = 0;
  if (!g || argc < 2 || JS_ToFloat64(ctx, &at, argv[0])) return JS_EXCEPTION;
  if (!(at >= 0 && at <= 1)) return JS_ThrowRangeError(ctx, "a colour stop's offset must be between 0 and 1");
  const char* color = JS_ToCString(ctx, argv[1]);
  if (!color) return JS_EXCEPTION;
  g->stops.push_back({float(at), color});
  JS_FreeCString(ctx, color);
  return JS_UNDEFINED;
}
const JSCFunctionListEntry gradient_functions[] = {JS_CFUNC_DEF("addColorStop", 2, add_stop)};

JSValue get_paint(JSContext* ctx, JSValueConst self, int stroke) {
  auto* c = static_cast<Context*>(JS_GetOpaque(self, context_class));
  const State& s = c->now;
  const JSValue object = stroke ? s.stroke : s.fill;
  if (!JS_IsUndefined(object)) return JS_DupValue(ctx, object);
  return JS_NewString(ctx, (stroke ? s.stroke_text : s.fill_text).c_str());
}
JSValue set_paint(JSContext* ctx, JSValueConst self, JSValueConst value, int stroke) {
  Context* c = drawing(self);
  if (!c) return JS_UNDEFINED;
  JSValue& object = stroke ? c->now.stroke : c->now.fill;
  std::string& text = stroke ? c->now.stroke_text : c->now.fill_text;
  if (auto* g = static_cast<Gradient*>(JS_GetOpaque(value, gradient_class))) {
    JS_FreeValue(ctx, object);
    object = JS_DupValue(ctx, value);
    c->drawn.put(uint32_t(stroke ? DIA_V_STROKE_GRADIENT : DIA_V_FILL_GRADIENT));
    c->drawn.put(g->kind);
    for (float v : g->p) c->drawn.put(v);
    c->drawn.put(uint32_t(g->stops.size()));
    for (const auto& stop : g->stops) {
      c->drawn.put(stop.at);
      c->drawn.put_text(stop.color);
    }
    return JS_UNDEFINED;
  }
  size_t length;
  const char* color = JS_ToCStringLen(ctx, &length, value);
  if (!color) return JS_EXCEPTION;
  // UIs set the same colour over and over inside loops.
  if (!JS_IsUndefined(object) || text != std::string_view(color, length)) {
    JS_FreeValue(ctx, object);
    object = JS_UNDEFINED;
    text.assign(color, length);
    c->drawn.put(uint32_t(stroke ? DIA_V_STROKE_COLOR : DIA_V_FILL_COLOR));
    c->drawn.put_text(text);
  }
  JS_FreeCString(ctx, color);
  return JS_UNDEFINED;
}

// ---------------------------------------------------------------- properties that are numbers

enum Number { Alpha, Width, Miter, DashOffset, ShadowBlur, ShadowX, ShadowY };
double& number(State& s, int which) {
  switch (which) {
    case Alpha: return s.alpha;
    case Width: return s.width;
    case Miter: return s.miter;
    case DashOffset: return s.dash_offset;
    case ShadowBlur: return s.shadow_blur;
    case ShadowX: return s.shadow_x;
    default: return s.shadow_y;
  }
}
void put_shadow(Context* c) {
  const State& s = c->now;
  c->drawn.put(uint32_t(DIA_V_SHADOW));
  c->drawn.put(float(s.shadow_blur));
  c->drawn.put(float(s.shadow_x));
  c->drawn.put(float(s.shadow_y));
  c->drawn.put_text(s.shadow_color);
}
JSValue get_number(JSContext* ctx, JSValueConst self, int which) {
  return JS_NewFloat64(ctx, number(static_cast<Context*>(JS_GetOpaque(self, context_class))->now, which));
}
JSValue set_number(JSContext* ctx, JSValueConst self, JSValueConst value, int which) {
  Context* c = drawing(self);
  double d;
  if (!c || JS_ToFloat64(ctx, &d, value) || !std::isfinite(d)) return JS_UNDEFINED;
  if (which == Alpha && (d < 0 || d > 1)) return JS_UNDEFINED;
  if ((which == Width || which == Miter) && d <= 0) return JS_UNDEFINED;
  if (which == ShadowBlur && d < 0) return JS_UNDEFINED;
  double& now = number(c->now, which);
  if (now == d) return JS_UNDEFINED;
  now = d;
  if (which >= ShadowBlur) put_shadow(c);
  else {
    constexpr uint32_t ops[] = {DIA_V_ALPHA, DIA_V_LINE_WIDTH, DIA_V_MITER, DIA_V_DASH_OFFSET};
    c->drawn.put(ops[which]);
    c->drawn.put(float(d));
  }
  return JS_UNDEFINED;
}

// ---------------------------------------------------------------- properties that are words

struct Word { const char* name; uint32_t value; };
constexpr Word caps[] = {{"butt", 0}, {"round", 1}, {"square", 2}};
constexpr Word joins[] = {{"miter", 0}, {"round", 1}, {"bevel", 2}};
constexpr Word aligns[] = {{"start", 0}, {"left", 0}, {"center", 1}, {"right", 2}, {"end", 2}};
constexpr Word baselines[] = {{"alphabetic", 0}, {"top", 1}, {"middle", 2}, {"bottom", 3}, {"hanging", 4}, {"ideographic", 5}};
constexpr Word blends[] = {{"source-over", 0}, {"multiply", 1}, {"screen", 2}, {"overlay", 3}, {"darken", 4}, {"lighten", 5}, {"color-dodge", 6}, {"color-burn", 7},
                           {"hard-light", 8}, {"soft-light", 9}, {"difference", 10}, {"exclusion", 11}, {"hue", 12}, {"saturation", 13}, {"color", 14}, {"luminosity", 15}, {"lighter", 16}, {"destination-out", 100}};
struct WordProperty { std::span<const Word> words; uint32_t State::*field; uint32_t op; };
const WordProperty word_properties[] = {{caps, &State::cap, DIA_V_CAP}, {joins, &State::join, DIA_V_JOIN}, {aligns, &State::align, DIA_V_ALIGN}, {baselines, &State::baseline, DIA_V_BASELINE}, {blends, &State::blend, DIA_V_BLEND}};

JSValue get_word(JSContext* ctx, JSValueConst self, int which) {
  const auto& p = word_properties[which];
  const uint32_t now = static_cast<Context*>(JS_GetOpaque(self, context_class))->now.*p.field;
  for (const Word& w : p.words) if (w.value == now) return JS_NewString(ctx, w.name);
  return JS_UNDEFINED;
}
JSValue set_word(JSContext* ctx, JSValueConst self, JSValueConst value, int which) {
  Context* c = drawing(self);
  if (!c) return JS_UNDEFINED;
  const char* name = JS_ToCString(ctx, value);
  if (!name) return JS_EXCEPTION;
  const auto& p = word_properties[which];
  for (const Word& w : p.words) {
    if (std::string_view(name) != w.name) continue;
    if (c->now.*p.field != w.value) {
      c->now.*p.field = w.value;
      c->drawn.put(p.op);
      c->drawn.put(w.value);
    }
    break;
  }
  JS_FreeCString(ctx, name);
  return JS_UNDEFINED;
}

// ---------------------------------------------------------------- font, spacing, shadow colour, dashes

enum Text { Font, Spacing, ShadowColor };
std::string& text_field(State& s, int which) { return which == Font ? s.font : which == Spacing ? s.spacing : s.shadow_color; }
JSValue get_text(JSContext* ctx, JSValueConst self, int which) {
  return JS_NewString(ctx, text_field(static_cast<Context*>(JS_GetOpaque(self, context_class))->now, which).c_str());
}
JSValue set_text(JSContext* ctx, JSValueConst self, JSValueConst value, int which) {
  Context* c = drawing(self);
  if (!c) return JS_UNDEFINED;
  const char* text = JS_ToCString(ctx, value);
  if (!text) return JS_EXCEPTION;
  std::string& now = text_field(c->now, which);
  if (now != text) {
    now = text;
    if (which == ShadowColor) put_shadow(c);
    else {
      c->drawn.put(uint32_t(DIA_V_FONT));
      c->drawn.put_text(c->now.font);
      c->drawn.put_text(c->now.spacing);
    }
  }
  JS_FreeCString(ctx, text);
  return JS_UNDEFINED;
}

JSValue set_dash(JSContext* ctx, JSValueConst self, int argc, JSValueConst* argv) {
  Context* c = drawing(self);
  if (!c || argc < 1 || !JS_IsArray(argv[0])) return JS_UNDEFINED;
  std::vector<float> dash;
  for (uint32_t i = 0; i < 64; i++) {
    JSValue item = JS_GetPropertyUint32(ctx, argv[0], i);
    if (JS_IsUndefined(item)) break;
    double d = NAN;
    JS_ToFloat64(ctx, &d, item);
    JS_FreeValue(ctx, item);
    if (!std::isfinite(d) || d < 0) return JS_UNDEFINED;
    dash.push_back(float(d));
  }
  if (dash.size() % 2) dash.insert(dash.end(), dash.begin(), dash.end());
  c->now.dash = dash;
  c->drawn.put(uint32_t(DIA_V_DASH));
  c->drawn.put(uint32_t(dash.size()));
  for (float v : dash) c->drawn.put(v);
  return JS_UNDEFINED;
}
JSValue get_dash(JSContext* ctx, JSValueConst self, int, JSValueConst*) {
  JSValue array = JS_NewArray(ctx);
  uint32_t i = 0;
  for (float v : static_cast<Context*>(JS_GetOpaque(self, context_class))->now.dash) JS_SetPropertyUint32(ctx, array, i++, JS_NewFloat64(ctx, v));
  return array;
}

const JSCFunctionListEntry context_functions[] = {
    PATH_FUNCTIONS,
    JS_CFUNC_MAGIC_DEF("beginPath", 0, path_close, DIA_V_BEGIN),
    JS_CFUNC_MAGIC_DEF("fill", 0, draw_path, DIA_V_FILL),
    JS_CFUNC_MAGIC_DEF("stroke", 0, draw_path, DIA_V_STROKE),
    JS_CFUNC_MAGIC_DEF("clip", 0, draw_path, DIA_V_CLIP),
    JS_CFUNC_MAGIC_DEF("clearRect", 4, context_op<4>, DIA_V_CLEAR_RECT),
    JS_CFUNC_MAGIC_DEF("fillRect", 4, context_op<4>, DIA_V_FILL_RECT),
    JS_CFUNC_MAGIC_DEF("strokeRect", 4, context_op<4>, DIA_V_STROKE_RECT),
    JS_CFUNC_MAGIC_DEF("transform", 6, context_op<6>, DIA_V_TRANSFORM),
    JS_CFUNC_MAGIC_DEF("setTransform", 6, context_op<6>, DIA_V_SET_TRANSFORM),
    JS_CFUNC_DEF("resetTransform", 0, reset_transform),
    JS_CFUNC_DEF("translate", 2, translate),
    JS_CFUNC_DEF("scale", 2, scale),
    JS_CFUNC_DEF("rotate", 1, rotate),
    JS_CFUNC_DEF("save", 0, save),
    JS_CFUNC_DEF("restore", 0, restore),
    JS_CFUNC_MAGIC_DEF("fillText", 3, draw_text, DIA_V_FILL_TEXT),
    JS_CFUNC_MAGIC_DEF("strokeText", 3, draw_text, DIA_V_STROKE_TEXT),
    JS_CFUNC_DEF("measureText", 1, measure_text),
    JS_CFUNC_MAGIC_DEF("createLinearGradient", 4, new_gradient, 1),
    JS_CFUNC_MAGIC_DEF("createRadialGradient", 6, new_gradient, 2),
    JS_CFUNC_MAGIC_DEF("createConicGradient", 3, new_gradient, 3),
    JS_CFUNC_DEF("setLineDash", 1, set_dash),
    JS_CFUNC_DEF("getLineDash", 0, get_dash),
    JS_CGETSET_MAGIC_DEF("fillStyle", get_paint, set_paint, 0),
    JS_CGETSET_MAGIC_DEF("strokeStyle", get_paint, set_paint, 1),
    JS_CGETSET_MAGIC_DEF("globalAlpha", get_number, set_number, Alpha),
    JS_CGETSET_MAGIC_DEF("lineWidth", get_number, set_number, Width),
    JS_CGETSET_MAGIC_DEF("miterLimit", get_number, set_number, Miter),
    JS_CGETSET_MAGIC_DEF("lineDashOffset", get_number, set_number, DashOffset),
    JS_CGETSET_MAGIC_DEF("shadowBlur", get_number, set_number, ShadowBlur),
    JS_CGETSET_MAGIC_DEF("shadowOffsetX", get_number, set_number, ShadowX),
    JS_CGETSET_MAGIC_DEF("shadowOffsetY", get_number, set_number, ShadowY),
    JS_CGETSET_MAGIC_DEF("lineCap", get_word, set_word, 0),
    JS_CGETSET_MAGIC_DEF("lineJoin", get_word, set_word, 1),
    JS_CGETSET_MAGIC_DEF("textAlign", get_word, set_word, 2),
    JS_CGETSET_MAGIC_DEF("textBaseline", get_word, set_word, 3),
    JS_CGETSET_MAGIC_DEF("globalCompositeOperation", get_word, set_word, 4),
    JS_CGETSET_MAGIC_DEF("font", get_text, set_text, Font),
    JS_CGETSET_MAGIC_DEF("letterSpacing", get_text, set_text, Spacing),
    JS_CGETSET_MAGIC_DEF("shadowColor", get_text, set_text, ShadowColor),
};

template <class T>
void delete_opaque(JSRuntime*, JSValueConst object) {
  JSClassID id;
  delete static_cast<T*>(JS_GetAnyOpaque(object, &id));
}

}  // namespace

void add_canvas_classes(JSContext* ctx, Commands* commands, ScriptHost* host) {
  JSRuntime* rt = JS_GetRuntime(ctx);
  {
    // The numbers are the same for every runtime. Two UIs may start at the same time during a swap.
    static std::mutex once;
    std::lock_guard lock(once);
    for (JSClassID* id : {&context_class, &gradient_class, &path_class}) JS_NewClassID(rt, id);
  }
  // The context object lives as long as the script: its one instance is freed with the JSContext.
  static const JSClassDef context_def = {.class_name = "CanvasRenderingContext2D"};
  static const JSClassDef gradient_def = {.class_name = "CanvasGradient", .finalizer = delete_opaque<Gradient>};
  static const JSClassDef path_def = {.class_name = "Path2D", .finalizer = delete_opaque<Path>};
  JS_NewClass(rt, context_class, &context_def);
  JS_NewClass(rt, gradient_class, &gradient_def);
  JS_NewClass(rt, path_class, &path_def);

  const auto prototype = [&](JSClassID id, std::span<const JSCFunctionListEntry> functions) {
    JSValue proto = JS_NewObject(ctx);
    JS_SetPropertyFunctionList(ctx, proto, functions.data(), int(functions.size()));
    JS_SetClassProto(ctx, id, proto);
    return proto;
  };
  prototype(context_class, context_functions);
  prototype(gradient_class, gradient_functions);
  JSValue path_proto = prototype(path_class, path_functions);
  JSValue constructor = JS_NewCFunction2(ctx, path_new, "Path2D", 1, JS_CFUNC_constructor, 0);
  JS_SetConstructor(ctx, constructor, path_proto);
  JSValue global = JS_GetGlobalObject(ctx);
  JS_SetPropertyStr(ctx, global, "Path2D", constructor);

  auto* s = new Shared{};
  s->context.finished = commands;
  s->context.host = host;
  s->context.object = JS_NewObjectClass(ctx, context_class);
  JS_SetOpaque(s->context.object, &s->context);
  JS_SetContextOpaque(ctx, s);
  JS_FreeValue(ctx, global);
}

JSValue begin_canvas(JSContext* ctx, uint32_t node) {
  Context& c = shared(ctx)->context;
  if (c.active) end_canvas(ctx, true);
  free_state(ctx, c.now);
  c.now = State{};
  c.active = true;
  c.node = node;
  return JS_DupValue(ctx, c.object);
}

bool end_canvas(JSContext* ctx, bool first) {
  Context& c = shared(ctx)->context;
  if (!c.active) return false;
  c.active = false;
  for (State& s : c.saved) free_state(ctx, s);
  c.saved.clear();
  Commands& shown = c.shown[c.node];
  const bool same = !first && shown.words == c.drawn.words && shown.text == c.drawn.text;
  if (same) {
    c.drawn.words.clear();
    c.drawn.text.clear();
    return false;
  }
  Commands& to = *c.finished;
  const size_t sizes[] = {c.drawn.words.size(), to.text.size(), c.drawn.text.size()};
  to.put(uint32_t(DIA_C_CANVAS));
  to.put(c.node);
  for (size_t size : sizes) to.put(uint32_t(size));
  to.words.insert(to.words.end(), c.drawn.words.begin(), c.drawn.words.end());
  to.text += c.drawn.text;
  std::swap(shown, c.drawn);
  c.drawn.words.clear();
  c.drawn.text.clear();
  return true;
}

void forget_canvas(JSContext* ctx, uint32_t node) { shared(ctx)->context.shown.erase(node); }

void free_canvas(JSContext* ctx) {
  auto* s = shared(ctx);
  for (State& state : s->context.saved) free_state(ctx, state);
  free_state(ctx, s->context.now);
  JS_FreeValue(ctx, s->context.object);
  delete s;
}

}  // namespace dia::engine
