// Lists the sizes of the screen, or switches to one: screen [width height]
#import <Cocoa/Cocoa.h>
#include <cstdio>
#include <cstdlib>
int main(int n, char** a) {
  CGDirectDisplayID d = CGMainDisplayID();
  NSArray* all = CFBridgingRelease(CGDisplayCopyAllDisplayModes(d, (__bridge CFDictionaryRef)@{(__bridge id)kCGDisplayShowDuplicateLowResolutionModes : @YES}));
  for (id m in all) {
    CGDisplayModeRef mode = (__bridge CGDisplayModeRef)m;
    const size_t w = CGDisplayModeGetWidth(mode), h = CGDisplayModeGetHeight(mode), pw = CGDisplayModeGetPixelWidth(mode);
    if (n < 3) printf("%zux%zu (%zu pixels wide) %.0f Hz\n", w, h, pw, CGDisplayModeGetRefreshRate(mode));
    else if (w == strtoul(a[1], 0, 10) && h == strtoul(a[2], 0, 10)) { CGDisplayConfigRef c; CGBeginDisplayConfiguration(&c); CGConfigureDisplayWithDisplayMode(c, d, mode, nullptr); printf("switch: %d\n", CGCompleteDisplayConfiguration(c, kCGConfigureForSession)); break; }
  }
  CGRect r = CGDisplayBounds(d);
  printf("now %.0f x %.0f\n", r.size.width, r.size.height);
}
