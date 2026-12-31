// Gives a virtual Mac a screen that is large enough for the tests' windows, and says "ready" then:
//   dia-screen <width> <height>                  changes the one that it has, until the session ends
//   dia-screen <width> <height> <scale> <hertz>  makes another one, which becomes the main one, and keeps it until this program is
//                                                ended. With a scale of 2 it's like a Retina screen.
#import <Cocoa/Cocoa.h>

#include <cstdio>
#include <cstdlib>

// Undocumented, part of CoreGraphics. Sizes are in pixels.
@interface CGVirtualDisplayDescriptor : NSObject
@property(strong) dispatch_queue_t queue;
@property(copy) NSString* name;
@property unsigned int maxPixelsWide, maxPixelsHigh, productID, vendorID, serialNum;
@property CGSize sizeInMillimeters;
@end
@interface CGVirtualDisplayMode : NSObject
- (instancetype)initWithWidth:(unsigned int)width height:(unsigned int)height refreshRate:(double)rate;
@end
@interface CGVirtualDisplaySettings : NSObject
@property(strong) NSArray* modes;
@property unsigned int hiDPI;
@end
@interface CGVirtualDisplay : NSObject
- (instancetype)initWithDescriptor:(CGVirtualDisplayDescriptor*)descriptor;
- (BOOL)applySettings:(CGVirtualDisplaySettings*)settings;
@property(readonly) unsigned int displayID;
@end

namespace {

void wait(double seconds) { [NSRunLoop.mainRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:seconds]]; }

// The mode with this many points and pixels.
CGDisplayModeRef mode(NSArray* modes, size_t width, size_t height, size_t pixels) {
  for (id one in modes) {
    CGDisplayModeRef const mode = (__bridge CGDisplayModeRef)one;
    if (CGDisplayModeGetWidth(mode) == width && CGDisplayModeGetHeight(mode) == height && CGDisplayModeGetPixelWidth(mode) == pixels) return mode;
  }
  return nullptr;
}

NSArray* modes(CGDirectDisplayID screen) {
  NSDictionary* const all = @{(__bridge id)kCGDisplayShowDuplicateLowResolutionModes : @YES};  // those with a scale of 2, too
  return CFBridgingRelease(CGDisplayCopyAllDisplayModes(screen, (__bridge CFDictionaryRef)all));
}

int another(unsigned width, unsigned height, unsigned scale, double hertz) {
  CGVirtualDisplayDescriptor* const about = [NSClassFromString(@"CGVirtualDisplayDescriptor") new];
  CGVirtualDisplaySettings* const settings = [NSClassFromString(@"CGVirtualDisplaySettings") new];
  const Class one = NSClassFromString(@"CGVirtualDisplayMode");
  if (!about || !settings || !one) return std::fprintf(stderr, "this macOS has no virtual screens\n"), 1;
  about.queue = dispatch_get_main_queue();
  about.name = @"Diastole's tests";
  about.maxPixelsWide = width * scale;
  about.maxPixelsHigh = height * scale;
  about.sizeInMillimeters = CGSizeMake(width * 25.4 / 110, height * 25.4 / 110);
  about.vendorID = 0xD1A;
  about.productID = about.serialNum = 1;
  static CGVirtualDisplay* screen;
  screen = [[NSClassFromString(@"CGVirtualDisplay") alloc] initWithDescriptor:about];
  settings.hiDPI = scale > 1;
  settings.modes = @[ [[one alloc] initWithWidth:width * scale height:height * scale refreshRate:hertz],
                      [[one alloc] initWithWidth:width height:height refreshRate:hertz] ];
  if (!screen || ![screen applySettings:settings]) return std::fprintf(stderr, "macOS makes no such screen\n"), 1;
  wait(1);

  const CGDirectDisplayID id = screen.displayID, before = CGMainDisplayID();
  NSArray* const all = modes(id);
  CGDisplayModeRef const wanted = mode(all, width, height, width * scale);
  CGDisplayConfigRef change;
  CGBeginDisplayConfiguration(&change);
  if (wanted) CGConfigureDisplayWithDisplayMode(change, id, wanted, nullptr);
  CGConfigureDisplayOrigin(change, id, 0, 0);
  if (before != id) CGConfigureDisplayOrigin(change, before, static_cast<int>(width), 0);
  CGCompleteDisplayConfiguration(change, kCGConfigureForSession);
  wait(1);
  NSScreen* const now = NSScreen.screens.firstObject;
  if (now.frame.size.width != width || now.backingScaleFactor != scale)
    return std::fprintf(stderr, "the screen has %.0f points and a scale of %.0f\n", now.frame.size.width, now.backingScaleFactor), 1;
  std::printf("ready: %.0f x %.0f points, scale %.0f, %ld Hz\n", now.frame.size.width, now.frame.size.height, now.backingScaleFactor,
              static_cast<long>(now.maximumFramesPerSecond));
  std::fflush(stdout);
  [NSRunLoop.mainRunLoop run];
  return 0;
}

}  // namespace

int main(int count, char** arguments) {
  if (count != 3 && count != 5) return std::fprintf(stderr, "usage: dia-screen <width> <height> [<scale> <hertz>]\n"), 2;
  const unsigned width = static_cast<unsigned>(std::strtoul(arguments[1], nullptr, 10)), height = static_cast<unsigned>(std::strtoul(arguments[2], nullptr, 10));
  if (count == 5) return another(width, height, static_cast<unsigned>(std::strtoul(arguments[3], nullptr, 10)), std::strtod(arguments[4], nullptr));

  const CGDirectDisplayID screen = CGMainDisplayID();
  NSArray* const all = modes(screen);
  if (CGDisplayModeRef const wanted = mode(all, width, height, width)) {
    CGDisplayConfigRef change;
    CGBeginDisplayConfiguration(&change);
    CGConfigureDisplayWithDisplayMode(change, screen, wanted, nullptr);
    if (CGCompleteDisplayConfiguration(change, kCGConfigureForSession) == kCGErrorSuccess) return std::printf("ready: %u x %u points\n", width, height), 0;
  }
  const CGRect now = CGDisplayBounds(screen);
  std::fprintf(stderr, "the screen can't have %u x %u points, it stays at %.0f x %.0f\n", width, height, now.size.width, now.size.height);
  return 1;
}
