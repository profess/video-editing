// Cuts by rule: the model says which silences or fillers to cut, and the app works out the ranges.
// The document only gets ordinary `remove_ranges` operations (plan 15 §4.7).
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
  /// `remove_ranges` requests, the last ranges first, so that the times of the later requests stay
  /// right.
  std::vector<OperationRequest> requests;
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

/// `cut_silences` and `cut_fillers`.
const std::vector<BulkCutTool>& bulk_cut_tools();

}  // namespace editor
