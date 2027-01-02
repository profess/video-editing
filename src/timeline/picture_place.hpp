// From a clip's own picture to the canvas and back, for dragging a mask on the preview.
#pragma once

#include <array>

#include "document/timeline.hpp"

namespace editor {

using Point = std::array<double, 2>;

/// From percent of the file's upright picture to canvas pixels, at a time of the timeline.
/// Without shaking, or the edge would tremble under the mouse.
Point picture_to_canvas(const Clip& clip, const AssetInfo& asset, int canvas_width,
                        int canvas_height, Ms at, const Point& percent);
Point canvas_to_picture(const Clip& clip, const AssetInfo& asset, int canvas_width,
                        int canvas_height, Ms at, const Point& pixels);

}  // namespace editor
