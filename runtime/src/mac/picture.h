// Pictures of a web view, as it really looks.
#pragma once

#import <WebKit/WebKit.h>

#include <filesystem>
#include <functional>
#include <string>

namespace dia::mac {

struct Picture {
  NSRect clip = NSZeroRect;  // points, from the upper left corner of the view. Empty: everything
  double scale = 1;          // pixels for each point. More than the window has would only be blurred.
};

// Writes a PNG. The page must have drawn already. An empty error means it worked.
void save_picture(WKWebView* view, Picture picture, std::filesystem::path file, std::function<void(std::string error)> done);

}  // namespace dia::mac
