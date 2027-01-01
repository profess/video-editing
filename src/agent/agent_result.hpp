// What an agent run leads to.
#pragma once

#include <rfl.hpp>
#include <string>
#include <vector>

#include "footage/edit_issues.hpp"
#include "model/llm.hpp"
#include "operations/apply_group.hpp"

namespace editor {

struct AgentResult {
  std::string reply;
  ProjectDocument document;
  std::vector<AppliedOperation> operations;
  int llm_calls = 0;
  TokenUsage usage;
  /// Perception calls made, as `{tool, args}`, for evaluation and debugging.
  std::vector<rfl::Generic> looked_at;
  /// Likely mistakes in `document` that the run made.
  std::vector<EditIssue> issues;
  /// The model was shown its mistakes. Calls, tokens and looks of that round count, even if its
  /// result was thrown away.
  bool reviewed = false;
};

}  // namespace editor
