// Which transitions play. A clip stores what was asked for; whether and how long it plays follows
// from the clips as they lie now, so no edit has to repair or remove one (plan 10 §4.3).
#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

#include "document/timeline.hpp"

namespace editor {

struct ActiveTransition {
  const Clip* before;
  /// As it was asked for; its length is `duration_ms` here. Belongs to the document.
  const TransitionIn* asked;
  Ms duration_ms;
};

/// The clip right before clips[i], at most one frame away. Null if there is none.
const Clip* clip_before(const std::vector<Clip>& clips, std::size_t i, Ms min_duration_ms);

/// The longest transition from one clip to the other. At most half of each clip is used, so two
/// transitions never meet.
Ms longest_transition(const Clip& before, const Clip& clip);
/// Two frames.
constexpr Ms shortest_transition(Ms min_duration_ms) { return 2 * min_duration_ms; }

/// How clips[i] comes in, for a track's clips in order of time. Nothing if it is a hard cut.
std::optional<ActiveTransition> active_transition(const std::vector<Clip>& clips, std::size_t i,
                                                  Ms min_duration_ms);

}  // namespace editor
