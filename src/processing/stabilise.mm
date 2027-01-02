#include "processing/stabilise.hpp"

#import <Vision/Vision.h>

#include <algorithm>
#include <cmath>
#include <cstring>

#include "processing/picture_steps.hpp"

extern "C" {
#include <libavutil/frame.h>
}

namespace editor {
namespace {

PixelBuffer copy_of(const AVFrame& gray) {
  PixelBuffer copy = make_buffer(gray.width, gray.height, kCVPixelFormatType_OneComponent8);
  CVPixelBufferLockBaseAddress(copy.get(), 0);
  auto* to = static_cast<std::uint8_t*>(CVPixelBufferGetBaseAddress(copy.get()));
  const std::size_t stride = CVPixelBufferGetBytesPerRow(copy.get());
  for (int row = 0; row < gray.height; ++row) {
    std::memcpy(to + static_cast<std::size_t>(row) * stride,
                gray.data[0] + static_cast<std::ptrdiff_t>(row) * gray.linesize[0],
                static_cast<std::size_t>(gray.width));
  }
  CVPixelBufferUnlockBaseAddress(copy.get(), 0);
  return copy;
}

/// Where the middle of the picture goes, how it turns and grows; the rest of the matrix is dropped.
Motion read_matrix(const matrix_float3x3& matrix, double width, double height) {
  const auto place = [&](double x, double y) {
    const auto at = [&](int row) {
      return matrix.columns[0][row] * x + matrix.columns[1][row] * y + matrix.columns[2][row];
    };
    return std::pair(at(0) / at(2), at(1) / at(2));
  };
  const double x = width / 2;
  const double y = height / 2;
  const auto [middle_x, middle_y] = place(x, y);
  const auto [left_x, left_y] = place(x - 1, y);
  const auto [right_x, right_y] = place(x + 1, y);
  const auto [low_x, low_y] = place(x, y - 1);
  const auto [high_x, high_y] = place(x, y + 1);
  // The part of the local change that is a turn and an enlargement.
  const double along = ((right_x - left_x) + (high_y - low_y)) / 4;
  const double across = ((right_y - left_y) - (high_x - low_x)) / 4;
  const double size = std::hypot(along, across);

  Motion motion{.movement = {.x = (middle_x - x) / width,
                             .y = (middle_y - y) / width,
                             .angle = std::atan2(across, along),
                             .log_size = std::log(size)}};
  const Movement& m = motion.movement;
  // No camera does this between two pictures. Written so that NaN fails too.
  const bool plausible = std::abs(m.x) < 1 && std::abs(m.y) < 1 && std::abs(m.angle) < 0.35 &&
                         std::abs(m.log_size) < 0.25;
  return plausible ? motion : Motion{.failed = true};
}

Motion motion_between(const PixelBuffer& before, const PixelBuffer& after) {
  @autoreleasepool {
    auto* request =
        [[VNHomographicImageRegistrationRequest alloc] initWithTargetedCVPixelBuffer:before.get()
                                                                             options:@{}];
    auto* handler = [[VNImageRequestHandler alloc] initWithCVPixelBuffer:after.get() options:@{}];
    NSError* error = nil;
    VNImageHomographicAlignmentObservation* found =
        [handler performRequests:@[ request ] error:&error] ? request.results.firstObject : nil;
    if (!found) return {.failed = true};
    return read_matrix(found.warpTransform, static_cast<double>(CVPixelBufferGetWidth(after.get())),
                       static_cast<double>(CVPixelBufferGetHeight(after.get())));
  }
}

}  // namespace

void CameraMeter::add(const AVFrame& frame, std::int64_t us) {
  PixelBuffer picture = copy_of(frame);
  if (!last_) {
    motions_.emplace_back();
    first_us_ = us;
    height_ = static_cast<double>(frame.height) / frame.width;
  } else if (is_cut(frame)) {
    motions_.push_back({.cut = true});
  } else {
    motions_.push_back(motion_between(last_, picture));
  }
  last_ = std::move(picture);
  last_us_ = us;
}

CameraPath CameraMeter::path(int percent) const {
  const double seconds = static_cast<double>(last_us_ - first_us_) / 1e6;
  const double rate = seconds > 0 ? static_cast<double>(motions_.size() - 1) / seconds : 30;
  return calm_path(motions_, height_, rate, percent);
}

Stabiliser::Stabiliser(CameraPath path) : path_(std::move(path)) {}

PixelBuffer Stabiliser::draw(const PixelBuffer& picture, std::size_t index) {
  const double width = static_cast<double>(CVPixelBufferGetWidth(picture.get()));
  const double height = static_cast<double>(CVPixelBufferGetHeight(picture.get()));
  const Movement correction =
      index < path_.corrections.size() ? path_.corrections[index] : Movement{};
  const double size = std::exp(correction.log_size) * path_.zoom;
  CGAffineTransform move =
      CGAffineTransformMakeTranslation(width / 2 + correction.x * width * path_.zoom,
                                       height / 2 + correction.y * width * path_.zoom);
  move = CGAffineTransformRotate(move, correction.angle);
  move = CGAffineTransformScale(move, size, size);
  move = CGAffineTransformTranslate(move, -width / 2, -height / 2);
  return drawer_.draw(picture, CVPixelBufferGetPixelFormatType(picture.get()), move);
}

}  // namespace editor
