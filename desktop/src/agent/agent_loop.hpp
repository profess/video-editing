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
#include "agent/stop.hpp"
#include "agent/tools/perception.hpp"
#include "footage/edit_issues.hpp"
#include "operations/apply_group.hpp"

namespace editor {

/// Changes only the prompt: `propose` (Plan mode) asks for a numbered plan in the reply.
enum class AgentMode { apply, propose };

struct AgentOptions {
  AgentMode mode = AgentMode::apply;
  int max_llm_calls = 16;
  std::chrono::milliseconds timeout{300'000};
  /// What the user wrote about the whole project; empty if nothing.
  std::string brief;
  /// After an edit with likely mistakes, the model gets one round to fix or explain them.
  bool review = true;
  /// Ends the run with AgentFailed `stopped`. The client needs it too, to end a request.
  const StopFlag* stop = nullptr;
};

struct AgentResult {
  std::string reply;
  ProjectDocument document;
  std::vector<AppliedOperation> operations;
  int llm_calls = 0;
  /// Perception calls made, as `{tool, args}`, for evaluation and debugging.
  std::vector<rfl::Generic> looked_at;
  /// Likely mistakes in `document` that the run made.
  std::vector<EditIssue> issues;
  /// The model was shown its mistakes. Calls and looks of that round count, even if its result
  /// was thrown away.
  bool reviewed = false;
};

/// The run ended without a reply. Nothing it did counts.
struct AgentFailed : std::runtime_error {
  enum class Code { step_limit, timeout, llm_error, stopped };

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
