#include "document/canvas.hpp"

#include <cmath>

#include "document/timeline.hpp"

namespace editor {

Rect contain_rect(int width, int height, int canvas_width, int canvas_height) {
  const std::int64_t w = width;
  const std::int64_t h = height;
  Rect rect;
  if (w * canvas_height > canvas_width * h) {
    rect.width = canvas_width;
    rect.height = static_cast<int>(divide(h * canvas_width, w));
  } else {
    rect.height = canvas_height;
    rect.width = static_cast<int>(divide(w * canvas_height, h));
  }
  rect.x = (canvas_width - rect.width) / 2;
  rect.y = (canvas_height - rect.height) / 2;
  return rect;
}

CanvasSize largest_canvas(int width, int height, int fps) {
  const double pixels = static_cast<double>(kMaxPixelRate) / fps;
  const double part = std::sqrt(pixels / (static_cast<double>(width) * height));
  // A little less than a whole number still means that number.
  const auto side = [&](int length) {
    return 2 * static_cast<int>(std::floor(length * part / 2 + 1e-9));
  };
  return {.width = side(width), .height = side(height)};
}

}  // namespace editor
