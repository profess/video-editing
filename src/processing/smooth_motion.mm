#include "processing/smooth_motion.hpp"

#import <VideoToolbox/VideoToolbox.h>

#include <optional>
#include <utility>
#include <vector>

#include "media/media_file.hpp"
#include "processing/picture_drawer.hpp"

namespace editor {
namespace {

/// The only format the frame rate conversion reads and writes.
constexpr OSType kFormat = kCVPixelFormatType_64RGBAHalf;
constexpr const char* kFailed = "the pictures in between could not be made";

API_AVAILABLE(macos(15.4))
VTFrameProcessorFrame* frame_of(const PixelBuffer& pixels, std::int64_t us) {
  return [[VTFrameProcessorFrame alloc] initWithBuffer:pixels.get()
                                 presentationTimeStamp:CMTimeMake(us, 1'000'000)];
}

}  // namespace

bool can_smooth_motion() {
  if (@available(macOS 15.4, *)) {
    Class configuration = VTFrameRateConversionConfiguration.class;
    // `isSupported` is the newer name of `processorSupported`.
    for (NSString* name in @[ @"isSupported", @"processorSupported" ]) {
      const SEL selector = NSSelectorFromString(name);
      if (![configuration respondsToSelector:selector]) continue;
      using Ask = BOOL (*)(Class, SEL);
      return reinterpret_cast<Ask>([configuration methodForSelector:selector])(configuration,
                                                                               selector);
    }
  }
  return false;
}

struct Smoother::State {
  int times = 2;
  Sink sink;
  PictureDrawer drawer;
  id processor;  // VTFrameProcessor; its type needs macOS 15.4
  std::optional<MadePicture> last;
  PixelBuffer last_for_processor;
  /// Whether the processor has just seen `last`.
  bool goes_on = false;

  API_AVAILABLE(macos(15.4))
  void start(const PixelBuffer& first) {
    auto* configuration = [[VTFrameRateConversionConfiguration alloc]
           initWithFrameWidth:static_cast<NSInteger>(CVPixelBufferGetWidth(first.get()))
                  frameHeight:static_cast<NSInteger>(CVPixelBufferGetHeight(first.get()))
           usePrecomputedFlow:NO
        qualityPrioritization:VTFrameRateConversionConfigurationQualityPrioritizationNormal
                     revision:VTFrameRateConversionConfiguration.defaultRevision];
    if (!configuration) throw MediaError("the picture is too large for smooth slow motion");
    processor = [[VTFrameProcessor alloc] init];
    NSError* error = nil;
    if (![processor startSessionWithConfiguration:configuration error:&error]) {
      throw MediaError(kFailed);
    }
  }

  API_AVAILABLE(macos(15.4))
  std::vector<PixelBuffer> between(const MadePicture& next, const PixelBuffer& next_pixels) {
    auto* phases = [NSMutableArray<NSNumber*> array];
    auto* targets = [NSMutableArray<VTFrameProcessorFrame*> array];
    std::vector<PixelBuffer> made;
    for (int i = 1; i < times; ++i) {
      made.push_back(make_buffer(static_cast<int>(CVPixelBufferGetWidth(next_pixels.get())),
                                 static_cast<int>(CVPixelBufferGetHeight(next_pixels.get())),
                                 kFormat));
      CVBufferPropagateAttachments(next_pixels.get(), made.back().get());
      [phases addObject:@(static_cast<double>(i) / times)];
      [targets addObject:frame_of(made.back(), time_between(next, i))];
    }
    auto* parameters = [[VTFrameRateConversionParameters alloc]
        initWithSourceFrame:frame_of(last_for_processor, last->us)
                  nextFrame:frame_of(next_pixels, next.us)
                opticalFlow:nil
         interpolationPhase:phases
             submissionMode:goes_on ? VTFrameRateConversionParametersSubmissionModeSequential
                                    : VTFrameRateConversionParametersSubmissionModeRandom
          destinationFrames:targets];
    NSError* error = nil;
    if (!parameters || ![processor processWithParameters:parameters error:&error]) {
      throw MediaError(kFailed);
    }
    return made;
  }

  std::int64_t time_between(const MadePicture& next, int i) const {
    return last->us + (next.us - last->us) * i / times;
  }
};

Smoother::Smoother(int times, Sink sink) : state_(std::make_unique<State>()) {
  if (!can_smooth_motion()) throw MediaError("smooth slow motion needs macOS 15.4");
  state_->times = times;
  state_->sink = std::move(sink);
}

Smoother::~Smoother() {
  if (@available(macOS 15.4, *)) [static_cast<VTFrameProcessor*>(state_->processor) endSession];
}

void Smoother::add(MadePicture picture) {
  @autoreleasepool {
    State& s = *state_;
    const OSType format = CVPixelBufferGetPixelFormatType(picture.pixels.get());
    PixelBuffer for_processor = s.drawer.draw(picture.pixels, kFormat);
    if (@available(macOS 15.4, *)) {
      if (!s.processor) s.start(picture.pixels);
      if (s.last) {
        std::vector<PixelBuffer> made;
        if (!picture.is_cut) made = s.between(picture, for_processor);
        for (int i = 1; i < s.times; ++i) {
          const auto index = static_cast<std::size_t>(i) - 1;
          s.sink({.pixels = made.empty() ? s.last->pixels : s.drawer.draw(made[index], format),
                  .us = s.time_between(picture, i)});
        }
        s.goes_on = !picture.is_cut;
      }
    }
    s.sink(picture);
    s.last = std::move(picture);
    s.last_for_processor = std::move(for_processor);
  }
}

}  // namespace editor
