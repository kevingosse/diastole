// What web views have in common on every system: the rules for a UI, and the scripts that watch it.
//
// A UI may draw, play sounds and talk to the app. It reaches no network, no files, and no windows but its own.
#pragma once

#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "core/json.h"
#include "core/package.h"

namespace dia {

struct WebHeader {
  const char* name;
  const char* value;
};
// For every file of a package.
extern const std::span<const WebHeader> kWebHeaders;
std::string content_type(const PackageFile& file);

// Runs before anything else in every document.
extern const std::string_view kWebBootstrap;

// The file for a URL without its origin, like "/web/app.js?1". Null if there is none, or if it's none of the page's
// business: the sources and the engine's files are in a package, too.
const PackageFile* web_file(const Package& package, std::string_view path);

// Expressions to evaluate out of the UI's reach. Both are promises.
// Fulfilled when everything the UI has done so far is on screen, or would be if it were in view.
extern const std::string_view kWebAfterPaint;
// Only for WebKit, which doesn't know `app-region: drag`: the places by which a window can be moved. The kit writes the same
// into `--app-region`. This script calls __diaMoveWindow(<how many clicks>), which each system has to bring along.
extern const std::string_view kWebDragRegions;
// The time between frames for a while, in ms.
std::string web_measure(double ms);
std::vector<double> read_frames(const Json& result);

}  // namespace dia
