// The cuts by rule: which silences or fillers to cut, or which clip to split at its scene changes.
#pragma once

#include <vector>

#include "agent/tools/planned_edits.hpp"

namespace editor {

/// `cut_silences`, `cut_fillers` and `split_at_shots`.
std::vector<PlannedEditTool> bulk_cut_tools();

}  // namespace editor
