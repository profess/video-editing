// The transitions there are: one row for each type, read by the operation, the invariants, the
// scene, the agent's description and the window.
#pragma once

#include <string>
#include <vector>

#include "document/document.hpp"

namespace editor {

/// Which angles a type can have.
enum class Angles {
  none,
  any,
  /// 0, 90, 180 and 270.
  quarter
};

struct TransitionKind {
  std::string type;
  /// In the window.
  std::string label;
  /// "fade", "wipe" or "movement".
  std::string group;
  /// For the agent.
  std::string about;
  /// The case in transition.frag, or 0 if it is made of ordinary layers. Never used again.
  int code = 0;
  Angles angles = Angles::none;
  // The usual values. They must not change once released: documents don't store them.
  int angle = 0;
  bool has_color = false;
  std::string color = "";
  /// Empty if it has no curve.
  std::string easing = "linear";
};

const std::vector<TransitionKind>& transition_kinds();
const TransitionKind& kind_of(const TransitionIn& transition);

bool allows_angle(const TransitionKind& kind, int degrees);
/// Whether only one of the clips is seen at any time: the dips, and `glitch_cut`.
bool shows_one_clip(const TransitionKind& kind);

/// Usual values are filled in.
struct TransitionValues {
  int angle = 0;
  /// "#RRGGBB" of a dip.
  std::string color;
  std::string easing;
};
TransitionValues values_of(const TransitionIn& transition);

/// Absent instead of usual values, so that equal transitions have equal JSON.
TransitionIn normal(TransitionIn transition);

}  // namespace editor
