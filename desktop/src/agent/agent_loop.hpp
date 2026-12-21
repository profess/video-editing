// The agent loop: a language model plans tool calls; the app checks and applies each one.
//
// Edits happen on a copy in memory. The caller decides whether to keep the result, and saves it
// as one undo group.
#pragma once

#include <chrono>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "agent/llm.hpp"
#include "agent/perception.hpp"
#include "operations/operation.hpp"

namespace editor {

/// Changes only the prompt: `propose` (Plan mode) asks for a numbered plan in the reply.
enum class AgentMode { apply, propose };

struct AppliedOperation {
  std::string op;
  /// The params as used: values converted and defaults filled in.
  rfl::Generic params;
  std::vector<std::string> created_ids;
};

struct AgentOptions {
  AgentMode mode = AgentMode::apply;
  int max_llm_calls = 16;
  std::chrono::milliseconds timeout{300'000};
};

struct AgentResult {
  std::string reply;
  ProjectDocument document;
  std::vector<AppliedOperation> operations;
  int llm_calls = 0;
  /// Perception calls made, as `{tool, args}`, for evaluation and debugging.
  std::vector<rfl::Generic> looked_at;
};

/// The run ended without a reply. Nothing it did counts.
struct AgentFailed : std::runtime_error {
  enum class Code { step_limit, timeout, llm_error };

  AgentFailed(Code code, const std::string& message, AgentResult so_far,
              std::optional<std::string> last_message)
      : std::runtime_error(message),
        code(code),
        so_far(std::move(so_far)),
        last_message(std::move(last_message)) {}

  Code code;
  AgentResult so_far;
  std::optional<std::string> last_message;
};

/// Runs the agent until it replies without calling tools, or throws AgentFailed. Blocks for as
/// long as the model takes, so call it off the UI thread.
AgentResult run_agent(const std::string& prompt, const ProjectDocument& document,
                      EditContext context, LlmClient& llm, PerceptionContext& perception,
                      const AgentOptions& options = {});

}  // namespace editor
