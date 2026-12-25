// Finds lines that were said more than once (plan 14 §4.6).
#pragma once

#include <string>
#include <vector>

#include "footage/footage.hpp"

namespace editor {

/// One time that a line was said, in timeline ms.
struct Take {
  Ms start_ms = 0;
  Ms end_ms = 0;
  std::string text;
  /// The range to remove to get rid of this take, with the pause after it.
  Ms cut_start_ms = 0;
  Ms cut_end_ms = 0;
};

/// Takes of the same line, in timeline order. At least two.
struct RetakeGroup {
  std::vector<Take> takes;
};

/// `footage` must be what `map_to_timeline` gives for `track`.
std::vector<RetakeGroup> find_retakes(const Track& track, const TimelineFootage& footage);

}  // namespace editor
