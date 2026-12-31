// A Surface drawn by Diastole's own engine, inside the app's process.
#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "../core.h"
#include "../view_surface.h"
#include "util.h"

namespace dia::win {

// Why the engine can't run on this PC. If it can, this is empty and the engine is loaded.
const std::string& engine_problem();

// Puts itself behind everything else in `container`. There must be no engine_problem(), and the package needs a variant for
// the engine. `stream_values` holds the numbers of all streams.
std::unique_ptr<ViewSurface> make_engine_surface(ViewSurface::Site& site, HWND container, Size size, uint32_t background,
                                                 std::shared_ptr<const Package> package, std::shared_ptr<const Desk> desk,
                                                 std::vector<float> stream_values, SurfaceClient& client);

}  // namespace dia::win
