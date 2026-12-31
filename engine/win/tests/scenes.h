#pragma once
#include "canvas.h"
#include <span>

namespace test {

struct Scene {
    const char* name;
    float width, height;                // CSS pixels
    Color background;
    void (*draw)(Canvas&);
    float mean, visible;                // how far it may be from Chromium: a little more than it was when this was written
};

std::span<const Scene> scenes();

}  // namespace test
