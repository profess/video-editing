#include "processing/person.hpp"

#import <Vision/Vision.h>

#include <algorithm>
#include <cstdint>
#include <vector>

#include "media/media_file.hpp"
#include "processing/made_writer.hpp"
#include "processing/picture_steps.hpp"

extern "C" {
#include <libavutil/frame.h>
#include <libavutil/pixfmt.h>
}

namespace editor {
namespace {

class VisionFinder : public PersonFinder {
 public:
  VisionFinder()
      : request_([[VNGeneratePersonSegmentationRequest alloc] init]),
        handler_([[VNSequenceRequestHandler alloc] init]) {
    request_.qualityLevel = VNGeneratePersonSegmentationRequestQualityLevelBalanced;
    request_.outputPixelFormat = kCVPixelFormatType_OneComponent8;
  }

  PixelBuffer find(const PixelBuffer& picture) override {
    @autoreleasepool {
      NSError* error = nil;
      if (![handler_ performRequests:@[ request_ ] onCVPixelBuffer:picture.get() error:&error]) {
        return nullptr;
      }
      VNPixelBufferObservation* found = request_.results.firstObject;
      return found ? keep_buffer(CVPixelBufferRetain(found.pixelBuffer)) : nullptr;
    }
  }

 private:
  VNGeneratePersonSegmentationRequest* request_;
  VNSequenceRequestHandler* handler_;
};

/// Whether at least a thousandth of it is a person.
bool has_somebody(const PixelBuffer& outline) {
  const std::size_t width = CVPixelBufferGetWidth(outline.get());
  const std::size_t height = CVPixelBufferGetHeight(outline.get());
  CVPixelBufferLockBaseAddress(outline.get(), kCVPixelBufferLock_ReadOnly);
  const auto* from = static_cast<const std::uint8_t*>(CVPixelBufferGetBaseAddress(outline.get()));
  const std::size_t stride = CVPixelBufferGetBytesPerRow(outline.get());
  std::size_t count = 0;
  for (std::size_t y = 0; y < height; ++y) {
    const auto* row = from + y * stride;
    count += static_cast<std::size_t>(
        std::count_if(row, row + width, [](std::uint8_t value) { return value > 127; }));
  }
  CVPixelBufferUnlockBaseAddress(outline.get(), kCVPixelBufferLock_ReadOnly);
  return count * 1000 >= width * height;
}

/// As a picture for the encoder: gray, in limited range. Without an outline it is black.
PixelBuffer as_picture(const PixelBuffer& outline, int width, int height) {
  PixelBuffer picture = make_buffer(width, height, kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange);
  CVPixelBufferLockBaseAddress(picture.get(), 0);
  if (outline) CVPixelBufferLockBaseAddress(outline.get(), kCVPixelBufferLock_ReadOnly);
  const auto* from =
      outline ? static_cast<const std::uint8_t*>(CVPixelBufferGetBaseAddress(outline.get()))
              : nullptr;
  const std::size_t from_stride = outline ? CVPixelBufferGetBytesPerRow(outline.get()) : 0;
  auto* luma = static_cast<std::uint8_t*>(CVPixelBufferGetBaseAddressOfPlane(picture.get(), 0));
  const std::size_t luma_stride = CVPixelBufferGetBytesPerRowOfPlane(picture.get(), 0);
  for (std::size_t y = 0; y < static_cast<std::size_t>(height); ++y) {
    for (std::size_t x = 0; x < static_cast<std::size_t>(width); ++x) {
      const int value = from ? from[y * from_stride + x] : 0;
      luma[y * luma_stride + x] = static_cast<std::uint8_t>(16 + (219 * value + 127) / 255);
    }
  }
  std::fill_n(static_cast<std::uint8_t*>(CVPixelBufferGetBaseAddressOfPlane(picture.get(), 1)),
              CVPixelBufferGetBytesPerRowOfPlane(picture.get(), 1) *
                  CVPixelBufferGetHeightOfPlane(picture.get(), 1),
              std::uint8_t{128});
  if (outline) CVPixelBufferUnlockBaseAddress(outline.get(), kCVPixelBufferLock_ReadOnly);
  CVPixelBufferUnlockBaseAddress(picture.get(), 0);
  return picture;
}

}  // namespace

std::unique_ptr<PersonFinder> new_person_finder() { return std::make_unique<VisionFinder>(); }

std::optional<Outline> make_person(
    const std::filesystem::path& video, const std::optional<MadeRange>& range,
    const std::filesystem::path& output, const std::function<bool(double)>& on_progress,
    const std::function<std::unique_ptr<PersonFinder>()>& new_finder) {
  const MediaFacts facts = probe(video);
  const MadeRange whole = range.value_or(MadeRange{0, facts.duration_ms});
  const double length = std::max<double>(1, static_cast<double>(whole.end_ms - whole.start_ms));

  std::unique_ptr<PersonFinder> finder;
  std::unique_ptr<PictureWriter> writer;
  PixelCopier copier;
  PictureFormat format;
  PixelBuffer last;                   // the newest outline, as a picture
  std::vector<std::int64_t> waiting;  // pictures before the first outline
  std::int64_t first_us = -1;
  std::size_t count = 0;
  std::size_t failed = 0;
  bool nobody = true;
  bool stopped = false;
  run_filters(
      video, MediaKind::video, "scdet=threshold=10,format=nv12",  // Vision gets 8 bits, also of HDR
      [&](const AVFrame& frame, std::int64_t us) {
        if (first_us < 0) first_us = us;
        if (!finder || is_cut(frame)) finder = new_finder();
        ++count;
        const PixelBuffer found = finder->find(copier.copy(frame));
        if (!found) {
          ++failed;
        } else {
          nobody = nobody && !has_somebody(found);
          const int width = static_cast<int>(CVPixelBufferGetWidth(found.get()));
          const int height = static_cast<int>(CVPixelBufferGetHeight(found.get()));
          if (!writer) {
            format = {
                .width = width,
                .height = height,
                .rate = facts.fps_den > 0 ? static_cast<double>(facts.fps_num) / facts.fps_den : 30,
                .matrix = AVCOL_SPC_BT709,
                .primaries = AVCOL_PRI_BT709,
                .transfer = AVCOL_TRC_BT709,
                .h264 = true};
            writer = std::make_unique<PictureWriter>(output, format);
            const PixelBuffer black = as_picture(nullptr, width, height);
            for (const std::int64_t earlier : waiting) writer->add(black, earlier - first_us);
          } else if (width != format.width || height != format.height) {
            throw MediaError("the size of the picture changes within the file");
          }
          last = as_picture(found, width, height);
        }
        if (writer) {
          writer->add(last, us - first_us);
        } else {
          waiting.push_back(us);
        }
        const double share =
            (static_cast<double>(us) / 1000 - static_cast<double>(whole.start_ms)) / length;
        stopped = !on_progress(std::clamp(share, 0.0, 1.0));
        return !stopped;
      },
      {.start_ms = whole.start_ms, .end_ms = range ? std::optional(whole.end_ms) : std::nullopt});
  if (stopped) return std::nullopt;
  if (count == 0) throw MediaError("the file has no pictures there");
  if (!writer || failed * 5 > count) {
    throw MediaError("too many of its pictures can't be looked at");
  }
  writer->finish();
  return Outline{.starts_at_ms = (first_us + 500) / 1000, .nobody = nobody};
}

}  // namespace editor
