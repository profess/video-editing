// The movement of a shaking picture. The same source time always gives the same place, so preview
// and export agree, and the pieces of a split clip shake as one.
#pragma once

#include <string>

namespace editor {

/// From -1 to 1 in each direction.
struct Jolt {
  double x = 0;
  double y = 0;
};

Jolt shake_at(const std::string& asset_id, double source_ms);

}  // namespace editor
