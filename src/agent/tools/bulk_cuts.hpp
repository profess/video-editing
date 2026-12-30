// Cuts by rule: the model says which silences or fillers to cut, or which clip to split at its
// scene changes, and the app works out the times. The document only gets ordinary `remove_ranges`
// and `split_clip` operations (plan 15 §4.7, plan 22 §4.4).
#pragma once

#include <cstdint>
#include <functional>
#include <rfl.hpp>
#include <string>
#include <vector>

#include "document/document.hpp"
#include "footage/footage.hpp"
#include "operations/apply_group.hpp"

namespace editor {

struct BulkCut {
  /// The last ones first, so that times and ids of the later requests stay right.
  std::vector<OperationRequest> requests;
  /// Or how many splits.
  std::int64_t ranges = 0;
  Ms removed_ms = 0;
  /// Why there are no ranges, or what is missing. Added to the answer.
  rfl::Generic::Object notes;
};

struct BulkCutTool {
  std::string name;
  std::string description;
  rfl::Generic params_schema;
  /// Checks the arguments and works out the cuts. Throws OperationError as operations do.
  std::function<BulkCut(const ProjectDocument&, const rfl::Generic&, const FootageIndexes&)> plan;
};

/// `cut_silences`, `cut_fillers` and `split_at_shots`.
const std::vector<BulkCutTool>& bulk_cut_tools();

}  // namespace editor
