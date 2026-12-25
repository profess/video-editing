// The review round: what the model is told about its likely mistakes, and whether it made things
// worse (plan 14 §4.3).
#pragma once

#include <string>
#include <vector>

#include "agent/agent_result.hpp"

namespace editor {

/// What the model is told after an edit with likely mistakes.
std::string review_request(const std::vector<EditIssue>& issues);

/// Whether the result of a review is worse than what it began with.
bool is_worse(const AgentResult& reviewed, const AgentResult& before,
              const ProjectDocument& original);

}  // namespace editor
