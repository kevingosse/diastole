// A Surface drawn by Diastole's own engine, inside the app's process.
#pragma once

#include <cstdint>
#include <memory>
#include <vector>

#include "../core/contract.h"
#include "../core/package.h"
#include "win_surface.h"

namespace dia::win {

// Puts itself behind everything else in `container`. Null if the engine can't run here, because diastole_engine.dll isn't
// next to this DLL or the package was built without a variant for it. `stream_values` holds the numbers of all streams.
std::unique_ptr<WinSurface> make_engine_surface(WinSurface::Site& site, HWND container, SIZE size, uint32_t background,
                                                std::shared_ptr<const Package> package, std::shared_ptr<const Contract> contract,
                                                std::vector<float> stream_values, SurfaceClient& client);

}  // namespace dia::win
