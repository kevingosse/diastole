#include "frame_watch.h"

#import <Cocoa/Cocoa.h>
#import <QuartzCore/QuartzCore.h>
#import <ScreenCaptureKit/ScreenCaptureKit.h>
#include <mach/mach_time.h>

#include <atomic>
#include <mutex>

struct FrameWatch::State {
  std::mutex mutex;
  bool stopped = false;
  Look look;
  SCStream* stream = nil;
  id output = nil;
  bool ok = false;
  std::atomic<double> latest{0};  // when the last picture was made
};

@interface FrameOutput : NSObject <SCStreamOutput>
@property(nonatomic, copy) void (^onFrame)(CMSampleBufferRef);
@end
@implementation FrameOutput
- (void)stream:(SCStream*)stream didOutputSampleBuffer:(CMSampleBufferRef)buffer ofType:(SCStreamOutputType)type {
  if (type == SCStreamOutputTypeScreen) self.onFrame(buffer);
}
@end

namespace {

// Waits for an answer that comes on another thread, and keeps this one going meanwhile.
bool wait_for(dispatch_semaphore_t answer) {
  for (const double until = FrameWatch::now_ms() + 10000; FrameWatch::now_ms() < until;) {
    if (dispatch_semaphore_wait(answer, DISPATCH_TIME_NOW) == 0) return true;
    CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.002, true);
  }
  return false;
}

}  // namespace

double FrameWatch::now_ms() { return CACurrentMediaTime() * 1000; }

FrameWatch::FrameWatch(AppWindow w, Look look) : state_(std::make_shared<State>()) {
  State& s = *state_;
  s.look = std::move(look);
  NSWindow* const window = ((__bridge NSView*)w).window;

  // Only what belongs to this program: that needs nobody's permission.
  __block SCWindow* found = nil;
  const dispatch_semaphore_t listed = dispatch_semaphore_create(0), started = dispatch_semaphore_create(0);
  [SCShareableContent getCurrentProcessShareableContentWithCompletionHandler:^(SCShareableContent* content, NSError* error) {
    for (SCWindow* const candidate in content.windows)
      if (candidate.windowID == static_cast<CGWindowID>(window.windowNumber)) found = candidate;
    if (error) NSLog(@"windows: %@", error);
    dispatch_semaphore_signal(listed);
  }];
  if (!wait_for(listed) || !found) return;

  SCStreamConfiguration* const c = [[SCStreamConfiguration alloc] init];
  c.width = static_cast<size_t>(window.frame.size.width);
  c.height = static_cast<size_t>(window.frame.size.height);
  c.pixelFormat = kCVPixelFormatType_32BGRA;
  c.colorSpaceName = kCGColorSpaceSRGB;
  c.minimumFrameInterval = kCMTimeZero;  // every frame
  c.queueDepth = 8;
  c.showsCursor = NO;
  c.ignoreShadowsSingleWindow = YES;

  FrameOutput* const output = [[FrameOutput alloc] init];
  output.onFrame = ^(CMSampleBufferRef buffer) {
    NSArray* const attachments = (__bridge NSArray*)CMSampleBufferGetSampleAttachmentsArray(buffer, false);
    NSDictionary* const about = attachments.firstObject;
    CVPixelBufferRef const picture = CMSampleBufferGetImageBuffer(buffer);
    s.latest = std::max(s.latest.load(), CMTimeGetSeconds(CMSampleBufferGetPresentationTimeStamp(buffer)) * 1000);
    if (!picture || [about[SCStreamFrameInfoStatus] integerValue] != SCFrameStatusComplete) return;  // nothing has changed
    // The moment it was composed, on the clock of now_ms().
    mach_timebase_info_data_t base;
    mach_timebase_info(&base);
    const double ms = [about[SCStreamFrameInfoDisplayTime] doubleValue] * base.numer / base.denom / 1e6;
    std::lock_guard lock(s.mutex);
    if (s.stopped) return;
    for (int look = 1; look <= kLooks; ++look) {
      if (look > 1) usleep(kPause * 1000);
      CVPixelBufferLockBaseAddress(picture, kCVPixelBufferLock_ReadOnly);
      const bool fine = s.look(ms, {static_cast<const uint8_t*>(CVPixelBufferGetBaseAddress(picture)), static_cast<uint32_t>(CVPixelBufferGetBytesPerRow(picture)),
                                    static_cast<uint32_t>(CVPixelBufferGetWidth(picture)), static_cast<uint32_t>(CVPixelBufferGetHeight(picture))}, look);
      CVPixelBufferUnlockBaseAddress(picture, kCVPixelBufferLock_ReadOnly);
      if (fine) break;
    }
  };
  s.output = output;
  s.stream = [[SCStream alloc] initWithFilter:[[SCContentFilter alloc] initWithDesktopIndependentWindow:found] configuration:c delegate:nil];
  NSError* error = nil;
  if (![s.stream addStreamOutput:output type:SCStreamOutputTypeScreen sampleHandlerQueue:dispatch_queue_create("frames", DISPATCH_QUEUE_SERIAL) error:&error]) return;
  __block bool ok = false;
  [s.stream startCaptureWithCompletionHandler:^(NSError* problem) {
    if (problem) NSLog(@"capture: %@", problem);
    ok = !problem;
    dispatch_semaphore_signal(started);
  }];
  s.ok = wait_for(started) && ok;
}

FrameWatch::~FrameWatch() {
  {
    std::lock_guard lock(state_->mutex);
    state_->stopped = true;
  }
  if (!state_->stream) return;
  const dispatch_semaphore_t stopped = dispatch_semaphore_create(0);
  // The state has to outlive the last frame.
  [state_->stream stopCaptureWithCompletionHandler:[state = state_, stopped](NSError*) { dispatch_semaphore_signal(stopped); }];
  wait_for(stopped);
}

bool FrameWatch::running() const { return state_->ok; }

void FrameWatch::catch_up() {
  const double now = now_ms();
  while (state_->latest < now && now_ms() < now + 1000) CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.002, true);  // none come while nothing changes
}
