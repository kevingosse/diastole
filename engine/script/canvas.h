// The canvas 2D API for scripts: records what is drawn as operations (dia_canvas_op).
#pragma once
#include <quickjs.h>

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace dia::engine {

class ScriptHost;

/// Commands of the current task, waiting to be sent.
struct Commands {
  std::vector<uint32_t> words;
  std::string text;

  void put(uint32_t word) { words.push_back(word); }
  void put(float value);
  /// Adds a string's place. Returns false when the value can't be turned into a string.
  bool put(JSContext* ctx, JSValueConst value);
  void put_text(std::string_view value);
};

/// Registers the classes CanvasRenderingContext2D, CanvasGradient and Path2D. Finished canvases go to `commands`.
void add_canvas_classes(JSContext* ctx, Commands* commands, ScriptHost* host);
/// Starts a new content for one canvas and returns the context to draw with.
JSValue begin_canvas(JSContext* ctx, uint32_t node);
void end_canvas(JSContext* ctx);
/// Before the JSContext itself is freed.
void free_canvas(JSContext* ctx);

}  // namespace dia::engine
