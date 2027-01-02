// Small videos that tests make for themselves.
#pragma once

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <functional>

#include "document/rate.hpp"
#include "media/pixel_buffer.hpp"
#include "processing/made_writer.hpp"

extern "C" {
#include <libavutil/pixfmt.h>
}

/// The brightness of picture, x and y.
using Shade = std::function<double(int, int, int)>;

/// Writes a video of gray pictures as the files of plan 29 are written, or as the outlines of
/// plan 31.
inline std::filesystem::path write_gray_video(const std::filesystem::path& path, int width,
                                              int height, editor::Rate rate, int count,
                                              const Shade& shade, bool outline = false) {
  editor::PictureWriter writer(
      path, {.width = width,
             .height = height,
             .rate = static_cast<double>(rate.num) / static_cast<double>(rate.den),
             .matrix = AVCOL_SPC_BT709,
             .primaries = AVCOL_PRI_BT709,
             .transfer = AVCOL_TRC_BT709,
             .h264 = outline});
  for (int i = 0; i < count; ++i) {
    const editor::PixelBuffer picture =
        editor::make_buffer(width, height, kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange);
    CVPixelBufferLockBaseAddress(picture.get(), 0);
    for (int plane = 0; plane < 2; ++plane) {
      auto* data = static_cast<std::uint8_t*>(
          CVPixelBufferGetBaseAddressOfPlane(picture.get(), static_cast<std::size_t>(plane)));
      const std::size_t stride =
          CVPixelBufferGetBytesPerRowOfPlane(picture.get(), static_cast<std::size_t>(plane));
      for (int y = 0; y < (plane == 0 ? height : height / 2); ++y) {
        for (int x = 0; x < width; ++x) {
          data[static_cast<std::size_t>(y) * stride + static_cast<std::size_t>(x)] =
              plane == 0 ? static_cast<std::uint8_t>(std::clamp(shade(i, x, y), 16.0, 235.0)) : 128;
        }
      }
    }
    CVPixelBufferUnlockBaseAddress(picture.get(), 0);
    writer.add(picture, std::int64_t{1'000'000} * i * rate.den / rate.num);
  }
  writer.finish();
  return path;
}
