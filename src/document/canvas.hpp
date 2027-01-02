// A picture's place on the canvas, in whole pixels.
#pragma once

#include <cstdint>

#include "document/document.hpp"

namespace editor {

struct Rect {
  int x = 0;
  int y = 0;
  int width = 0;
  int height = 0;
  bool operator==(const Rect&) const = default;
};

/// Fits a picture into the canvas with its shape kept, centred, in whole pixels.
Rect contain_rect(int width, int height, int canvas_width, int canvas_height);

/// The largest even size with about the shape of `width` x `height` that a project can have at
/// this frame rate.
struct CanvasSize {
  int width = 0;
  int height = 0;
};
CanvasSize largest_canvas(int width, int height, int fps);

constexpr bool is_too_heavy(std::int64_t width, std::int64_t height, std::int64_t fps) {
  return width * height * fps > kMaxPixelRate;
}

}  // namespace editor
