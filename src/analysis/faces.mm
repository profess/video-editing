#include "analysis/faces.hpp"

#import <Vision/Vision.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>
#include <utility>

#include "media/media_file.hpp"
#include "media/pixel_buffer.hpp"

extern "C" {
#include <libavutil/frame.h>
}

namespace editor {
namespace {

/// A BGRA picture for Vision.
PixelBuffer copied(const AVFrame& frame) {
  PixelBuffer buffer = make_buffer(frame.width, frame.height, kCVPixelFormatType_32BGRA);
  CVPixelBufferLockBaseAddress(buffer.get(), 0);
  auto* to = static_cast<std::uint8_t*>(CVPixelBufferGetBaseAddress(buffer.get()));
  const std::size_t stride = CVPixelBufferGetBytesPerRow(buffer.get());
  for (int row = 0; row < frame.height; ++row) {
    std::memcpy(to + static_cast<std::size_t>(row) * stride,
                frame.data[0] + static_cast<std::ptrdiff_t>(row) * frame.linesize[0],
                static_cast<std::size_t>(frame.width) * 4);
  }
  CVPixelBufferUnlockBaseAddress(buffer.get(), 0);
  return buffer;
}

FaceBoxes faces_in(const AVFrame& frame, Ms at_ms) {
  @autoreleasepool {
    const PixelBuffer picture = copied(frame);
    VNDetectFaceRectanglesRequest* request = [[VNDetectFaceRectanglesRequest alloc] init];
    VNImageRequestHandler* handler =
        [[VNImageRequestHandler alloc] initWithCVPixelBuffer:picture.get() options:@{}];
    NSError* error = nil;
    if (![handler performRequests:@[ request ] error:&error]) {
      throw MediaError("looking for faces failed: " +
                       std::string(error.localizedDescription.UTF8String));
    }
    FaceBoxes boxes;
    for (VNFaceObservation* face in request.results) {
      const CGRect box = face.boundingBox;  // from 0 to 1, counted from the bottom left
      const auto thousandths = [](double share) {
        return static_cast<int>(std::lround(share * 1000));
      };
      const FaceBox found{.at_ms = at_ms,
                          .x = thousandths(CGRectGetMidX(box)),
                          .y = thousandths(1 - CGRectGetMidY(box)),
                          .width = thousandths(box.size.width),
                          .height = thousandths(box.size.height)};
      if (found.width > 0 && found.height > 0) boxes.push_back(found);
    }
    return boxes;
  }
}

}  // namespace

FacesData find_faces(const std::filesystem::path& path, Ms duration_ms, std::vector<Ms> cuts,
                     const std::function<void(Ms)>& on_position, const StopFlag* stop) {
  std::erase_if(cuts, [&](Ms cut) { return cut <= 0 || cut >= duration_ms; });
  std::ranges::sort(cuts);
  std::vector<FaceBoxes> pictures;
  run_filters(path, MediaKind::video, std::string(kFacePictures) + ",scale=-2:540,format=bgra",
              [&](const AVFrame& frame, std::int64_t) {
                pictures.push_back(faces_in(frame, static_cast<Ms>(pictures.size()) * kFaceStepMs));
                return !is_stopped(stop);
              },
              {.on_position = on_position});
  throw_if_stopped(stop);
  FacesData data{.faces = join_faces(pictures, cuts, duration_ms)};
  data.cuts = std::move(cuts);
  return data;
}

}  // namespace editor
