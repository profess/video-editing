// The user prompt that revises an earlier proposal.
//
// The agent keeps no conversation. A revision gets the original request, the previous proposal's
// reply and operations (bounded), and every piece of feedback so far, oldest first.
#pragma once

#include <string>
#include <vector>

#include "agent/agent_loop.hpp"

namespace editor {

struct ReviseRequest {
  std::string root_prompt;
  std::vector<std::string> feedback;
  std::string previous_reply;
  std::vector<AppliedOperation> previous_operations;
  /// The project was edited after the previous proposal was made.
  bool stale = false;
};

std::string build_revise_prompt(const ReviseRequest& request);

}  // namespace editor
