// Works out how to move and turn each picture so that the camera seems calm (plan 29 §4.6). Only
// numbers: `stabilise` measures them and draws.
#pragma once

#include <vector>

namespace editor {

/// How things move in the picture, about its middle. Lengths are parts of the picture's width, y
/// goes up, angles are radians against the clock.
struct Movement {
  double x = 0;
  double y = 0;
  double angle = 0;
  double log_size = 0;
};

/// From the picture before to this one.
struct Motion {
  Movement movement;
  /// It could not be measured; counts as none.
  bool failed = false;
  /// This picture is the first of another shot.
  bool cut = false;
};

struct CameraPath {
  /// How much all pictures are enlarged, which hides their edges.
  double zoom = 1;
  /// What to do to each picture before it is enlarged.
  std::vector<Movement> corrections;
};

/// `motions` has one entry for each picture; that of the first doesn't matter. `height` is a part
/// of the width. Throws MediaError if too many could not be measured.
CameraPath calm_path(const std::vector<Motion>& motions, double height, double pictures_per_second,
                     int percent);

}  // namespace editor
