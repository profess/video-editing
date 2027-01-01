// Where a shape is at a moment, and how much of it is there.
#pragma once

#include <array>
#include <string>
#include <vector>

#include "document/document.hpp"
#include "playback/placement.hpp"

namespace editor {

struct ShapeLayer {
  std::string item_id;
  std::string shape;
  /// For colours, corners, outline, gradient and reveal.
  ShapeStyle style;
  /// With keyframes applied.
  Placement place;
  /// From 0 to 1.
  double revealed = 1;
};

/// At a project frame on which the shape is visible.
ShapeLayer shape_layer(const ShapeItem& item, std::int64_t frame, int fps, int canvas_width,
                       int canvas_height);

/// The corners of a triangle, star or arrow, at most 10: from -1 to 1 on both axes, y down. None
/// for the others.
std::vector<std::array<double, 2>> shape_corners(const std::string& shape);

}  // namespace editor
