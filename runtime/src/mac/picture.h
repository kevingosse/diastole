// Pictures of a web view, as it really looks.
#pragma once

#import <WebKit/WebKit.h>

#include <filesystem>
#include <functional>
#include <string>

namespace dia::mac {

struct Picture {
  NSRect clip = NSZeroRect;  // points, from the upper left corner. Empty: everything
};

// Writes a PNG. An empty error means it worked.
void save_picture(WKWebView* view, Picture picture, std::filesystem::path file, std::function<void(std::string error)> done);

}  // namespace dia::mac
