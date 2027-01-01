#include "agent/agent_loop.hpp"

#include <algorithm>
#include <cstdio>
#include <rfl/json.hpp>
#include <utility>

#include "agent/edit_review.hpp"
#include "agent/json_text.hpp"
#include "agent/prompts/system_prompt.hpp"
#include "agent/tool_runner.hpp"
#include "agent/tools/tools.hpp"
#include "document/text.hpp"

namespace editor {
namespace {

using rfl::Generic;

/// Only the newest batches of frames stay in the conversation.
constexpr std::size_t kKeepImageMessages = 2;
/// A review doesn't begin with less time than this left.
constexpr std::chrono::seconds kReviewTime{30};

}  // namespace

AgentResult run_agent(const std::string& prompt, const ProjectDocument& document,
                      EditContext context, LlmClient& llm, PerceptionContext& perception,
                      const AgentOptions& options) {
  const Deadline deadline = std::chrono::steady_clock::now() + options.timeout;
  context.actor = Actor::agent;
  perception.assets = context.assets;
  const std::vector<Generic> tools = tool_definitions(perception.frames != nullptr);
  std::vector<Message> messages = {
      text_message("system",
                   system_prompt(document, context, perception, options.mode, options.brief)),
      text_message("user", prompt)};
  std::vector<std::size_t> image_messages;  // where frames are in `messages`
  /// The server refuses answers it gets back if something before them has changed.
  bool keep_messages = false;
  std::optional<std::string> last_message;
  ToolRunner runner(document, std::move(context), perception);
  AgentResult& result = runner.result;
  ProgressTracker progress(rfl::json::write(messages).size() + rfl::json::write(tools).size(),
                           options.on_progress);
  const OnWriting on_writing = [&](const Writing& writing) { progress.writing(writing); };

  const Ms one_frame = min_duration_ms(document);
  const std::vector<EditIssue> issues_before =
      find_issues(document, perception.footage, perception.assets);
  const auto find_new_issues = [&] {
    return new_issues(issues_before,
                      find_issues(result.document, perception.footage, perception.assets),
                      one_frame);
  };
  const auto fail = [&](AgentFailed::Code code, const std::string& message) {
    result.issues = find_new_issues();
    return AgentFailed(code, message, result, last_message);
  };
  const auto check = [&] {
    if (is_stopped(options.stop)) throw fail(AgentFailed::Code::stopped, "stopped");
    if (std::chrono::steady_clock::now() < deadline) return;
    const double seconds = std::chrono::duration<double>(options.timeout).count();
    char text[64];
    std::snprintf(text, sizeof text, "the agent did not finish within %g s", seconds);
    throw fail(AgentFailed::Code::timeout, text);
  };

  // Until the model replies without calling tools. Throws AgentFailed.
  const auto run = [&] {
    while (result.llm_calls < options.max_llm_calls) {
      ++result.llm_calls;
      if (image_messages.size() > kKeepImageMessages && !keep_messages) {
        messages[image_messages.front()] =
            text_message("user", "[frames from an earlier view_frames call omitted]");
        image_messages.erase(image_messages.begin());
      }
      LlmResponse response;
      try {
        response = llm.complete(messages, tools, deadline, on_writing);
      } catch (const LlmError& error) {
        result.usage = progress.broke_off();
        check();  // running out of time and stopping also end the call
        throw fail(AgentFailed::Code::llm_error, error.what());
      }
      result.usage = progress.answered(response.usage);
      check();
      keep_messages = keep_messages || response.blocks;
      last_message = response.content;
      if (response.tool_calls.empty()) {
        result.reply = strip(response.content.value_or(""));
        if (result.reply.empty()) result.reply = "Done.";
        result.issues = find_new_issues();
        return;
      }
      messages.push_back(assistant_message(response));
      for (const ToolCall& call : response.tool_calls) {
        messages.push_back(tool_message(call.id, json_text(runner.run(call))));
        check();
      }
      if (runner.has_images()) {
        image_messages.push_back(messages.size());
        messages.push_back(runner.take_images());
      }
    }
    throw fail(AgentFailed::Code::step_limit, "the agent did not finish within " +
                                                  std::to_string(options.max_llm_calls) +
                                                  " model calls");
  };

  run();
  if (!options.review || result.operations.empty() || result.issues.empty() ||
      result.llm_calls >= options.max_llm_calls ||
      std::chrono::steady_clock::now() + kReviewTime > deadline) {
    return std::move(result);
  }
  AgentResult before = result;
  messages.push_back(text_message("assistant", result.reply));
  messages.push_back(text_message("user", review_request(result.issues)));
  progress.working_on("Checking the edit");
  bool keep_before = false;
  try {
    run();
    keep_before = is_worse(result, before, document);
  } catch (const AgentFailed& failed) {
    if (failed.code == AgentFailed::Code::stopped) throw;
    keep_before = true;
  }
  if (keep_before) {
    before.llm_calls = result.llm_calls;
    before.usage = result.usage;
    before.looked_at = std::move(result.looked_at);
    result = std::move(before);
  }
  result.reviewed = true;
  return std::move(result);
}

}  // namespace editor
