#include "picture.h"

#import <ScreenCaptureKit/ScreenCaptureKit.h>

#include <cmath>
#include <memory>
#include <utility>

#include "../core/package.h"

namespace dia::mac {

namespace {

using Image = std::shared_ptr<std::remove_pointer_t<CGImageRef>>;
Image keep(CGImageRef image) { return {image ? CGImageRetain(image) : nullptr, CGImageRelease}; }

void write_png(CGImageRef image, const std::filesystem::path& file, const std::function<void(std::string error)>& done) {
  NSBitmapImageRep* const bitmap = [[NSBitmapImageRep alloc] initWithCGImage:image];
  NSData* const png = [bitmap representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
  const std::string_view bytes(static_cast<const char*>(png.bytes), png.length);
  done(write_file(file, bytes) ? "" : "can't write " + path_to_utf8(file));
}

// The system's picture of a window, even if it's covered. No app needs a permission for its own windows. macOS 26 refuses if
// the window is outside of all screens. Calls back on the main thread, with nothing if it didn't work or took too long.
API_AVAILABLE(macos(14.4)) void take_window(NSWindow* window, double scale, std::function<void(Image)> done) {
  const auto number = static_cast<CGWindowID>(window.windowNumber);
  const auto open = std::make_shared<bool>(true);  // main thread only
  const auto answer = [open, done = std::move(done)](CGImageRef image) {
    dispatch_async(dispatch_get_main_queue(), [open, done, image = keep(image)] {
      if (std::exchange(*open, false)) done(image);
    });
  };
  dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 3 * NSEC_PER_SEC), dispatch_get_main_queue(), ^{ answer(nullptr); });
  [SCShareableContent getCurrentProcessShareableContentWithCompletionHandler:^(SCShareableContent* content, NSError*) {
    SCWindow* found = nil;
    for (SCWindow* const w in content.windows)
      if (w.windowID == number) found = w;
    if (!found) return answer(nullptr);
    SCStreamConfiguration* const c = [[SCStreamConfiguration alloc] init];
    c.width = static_cast<size_t>(std::lround(found.frame.size.width * scale));
    c.height = static_cast<size_t>(std::lround(found.frame.size.height * scale));
    c.colorSpaceName = kCGColorSpaceSRGB;
    c.showsCursor = NO;
    c.ignoreShadowsSingleWindow = YES;
    c.captureResolution = SCCaptureResolutionBest;
    [SCScreenshotManager captureImageWithFilter:[[SCContentFilter alloc] initWithDesktopIndependentWindow:found] configuration:c
                              completionHandler:^(CGImageRef image, NSError*) { answer(image); }];
  }];
}

// What the page draws when WebKit asks it to. Blurred backgrounds are missing there, and perspective looks different. But it
// works for a page that can't be seen at all.
void take_page(WKWebView* view, NSRect part, std::function<void(Image, std::string error)> done) {
  WKSnapshotConfiguration* const options = [[WKSnapshotConfiguration alloc] init];
  options.rect = part;
  [view takeSnapshotWithConfiguration:options completionHandler:^(NSImage* image, NSError* error) {
    if (image) done(keep([image CGImageForProposedRect:nil context:nil hints:nil]), "");
    else done({}, error ? error.localizedDescription.UTF8String : "the web view returned no picture");
  }];
}

}  // namespace

void save_picture(WKWebView* view, Picture picture, std::filesystem::path file, std::function<void(std::string error)> done) {
  const NSRect part = NSIsEmptyRect(picture.clip) ? view.bounds : picture.clip;
  // By value: a block that keeps a reference doesn't copy what it refers to.
  const std::function<void()> second_best = [view, part, file, done] {
    take_page(view, part, [file, done](const Image& image, const std::string& error) { image ? write_png(image.get(), file, done) : done(error); });
  };
  NSWindow* const window = view.window;
  if (!window || !window.visible || view.hiddenOrHasHiddenAncestor) return second_best();
  if (@available(macOS 14.4, *)) {
    // Where the part is in the window, counted from the top and in pixels.
    const NSRect place = [view convertRect:part toView:nil];
    const double scale = picture.scale, top = window.frame.size.height - NSMaxY(place);
    const CGRect pixels = CGRectIntegral(CGRectMake(place.origin.x * scale, top * scale, place.size.width * scale, place.size.height * scale));
    take_window(window, scale, [=](const Image& image) {
      const Image cut(image ? CGImageCreateWithImageInRect(image.get(), pixels) : nullptr, CGImageRelease);
      cut ? write_png(cut.get(), file, done) : second_best();
    });
    return;
  }
  second_best();
}

}  // namespace dia::mac
