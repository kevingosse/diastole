// Layers that are seen at an angle, for CSS 3D transforms. See DIA_SHEET in dia_gpu.h.
#pragma once

#include "area.h"
#include "dia_gpu.h"

namespace dia {

class Sheet {
public:
    explicit Sheet(const dia_filter& filter);

    // Everything in which an area can be seen, or from where it's seen. Empty if all of it is behind the viewer, or if the
    // sheet is seen exactly from the side.
    Area on_screen(Area on_sheet) const;
    Area on_sheet(Area on_screen) const;

    // The pixels that one pixel of the sheet can cover, across or down, somewhere in this area of the screen.
    int32_t magnification(Area on_screen) const;

private:
    double to_sheet_[9], to_screen_[9];
};

}  // namespace dia
