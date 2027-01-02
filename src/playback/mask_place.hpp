// Where a mask lies in the drawn picture at a moment.
#pragma once

#include <optional>
#include <vector>

#include "document/document.hpp"
#include "playback/placement.hpp"

namespace editor {

/// An area in the drawn picture: 0 to 1 is inside it.
struct AreaNow {
  bool ellipse = false;
  /// The middle.
  double x = 0;
  double y = 0;
  double width = 0;
  double height = 0;
  /// Degrees clockwise on the screen, on top of the picture's rotation.
  double rotation = 0;
  /// Of the shorter side as it is drawn, from 0 to 0.5.
  double corner = 0;
};

struct MaskNow {
  /// Only those that are there now. Without one the mask is empty.
  std::vector<AreaNow> areas;
  /// Of the height of the drawn picture.
  double feather = 0;
  bool inverted = false;
  /// It is the persons in the picture, and there are no areas.
  bool person = false;
};

/// Null if the mask counts as the whole picture at this time. `source_ms` must lie in the file.
std::optional<MaskNow> mask_now(const Mask& mask, const Placement& place, double source_ms);

}  // namespace editor
