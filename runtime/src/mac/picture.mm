#include "picture.h"

#include "../core/package.h"

namespace dia::mac {

// By value: a block that keeps a reference doesn't copy what it refers to.
void save_picture(WKWebView* view, Picture picture, std::filesystem::path file, std::function<void(std::string error)> done) {
  WKSnapshotConfiguration* const options = [[WKSnapshotConfiguration alloc] init];
  if (!NSIsEmptyRect(picture.clip)) options.rect = picture.clip;
  [view takeSnapshotWithConfiguration:options completionHandler:^(NSImage* image, NSError* error) {
    if (!image) return done(error ? error.localizedDescription.UTF8String : "the web view returned no picture");
    CGImageRef const pixels = [image CGImageForProposedRect:nil context:nil hints:nil];
    NSBitmapImageRep* const bitmap = [[NSBitmapImageRep alloc] initWithCGImage:pixels];
    NSData* const png = [bitmap representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
    const std::string_view bytes(static_cast<const char*>(png.bytes), png.length);
    done(write_file(file, bytes) ? "" : "can't write " + path_to_utf8(file));
  }];
}

}  // namespace dia::mac
