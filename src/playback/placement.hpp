// Where and how a clip's picture is drawn.
#pragma once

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

/// Lengths in canvas pixels.
struct Placement {
  double centre_x = 0;
  double centre_y = 0;
  double width = 0;
  double height = 0;
  /// Degrees, clockwise.
  double rotation = 0;
  double opacity = 1;
  /// The part of the upright picture that is used, each from 0 to 1.
  double left = 0;
  double top = 0;
  double across = 1;
  double down = 1;
};

/// For a clip whose upright picture is `width` x `height`, at a time of its source.
Placement placement_of(const Clip& clip, int width, int height, int canvas_width, int canvas_height,
                       double source_ms);

/// A whole picture in `rect`.
Placement placed(const Rect& rect);

/// Hides everything below it.
bool covers(const Placement& place, int canvas_width, int canvas_height);

}  // namespace editor
