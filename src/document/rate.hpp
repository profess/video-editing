// A frame rate as a fraction.
#pragma once

#include <cstdint>

namespace editor {

/// Frames per second as a fraction.
struct Rate {
  std::int64_t num = 0;
  std::int64_t den = 1;
};

}  // namespace editor
