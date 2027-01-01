// One decoded picture, in memory that the GPU can read without a copy.
#pragma once

#include <CoreVideo/CoreVideo.h>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <type_traits>

namespace editor {

/// How to turn a picture's stored values into colours.
struct Colour {
  enum class Matrix { bt601, bt709, bt2020 };
  enum class Transfer { sdr, hlg, pq };
  Matrix matrix = Matrix::bt709;
  Transfer transfer = Transfer::sdr;
  bool full_range = false;
};

struct Picture {
  /// When it is shown, in µs from the file's start.
  std::int64_t us = 0;
  /// Luma and chroma planes, 8 or 10 bits (NV12 or P010), or 32BGRA, multiplied by opacity: a
  /// still.
  std::shared_ptr<std::remove_pointer_t<CVPixelBufferRef>> pixels;
  Colour colour;
};

}  // namespace editor
