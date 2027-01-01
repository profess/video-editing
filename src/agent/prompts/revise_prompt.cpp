#include "agent/prompts/revise_prompt.hpp"

#include <algorithm>

#include "agent/json_text.hpp"
#include "document/generic.hpp"
#include "document/text.hpp"

namespace editor {
namespace {

constexpr std::size_t kMaxReplyCharacters = 4000;
constexpr std::size_t kMaxOperations = 50;

std::string shorten(const std::string& reply) {
  const std::u32string characters = decode_utf8(reply);
  if (characters.size() <= kMaxReplyCharacters) return reply;
  return encode_utf8(characters.substr(0, kMaxReplyCharacters)) + "…";
}

/// The params without what can be very long: up to 500 captions or ids each.
rfl::Generic short_params(const AppliedOperation& operation) {
  constexpr std::size_t kMaxIds = 10;
  const auto fields = operation.params.to_object();
  if (!fields) return operation.params;
  rfl::Generic::Object params = *fields;
  if (operation.op == "add_captions") {
    const auto captions =
        params.get("captions").and_then([](const rfl::Generic& list) { return list.to_array(); });
    if (!captions || captions->empty()) return operation.params;
    std::vector<std::int64_t> starts;
    std::vector<std::int64_t> ends;
    for (const rfl::Generic& entry : *captions) {
      const auto caption = entry.to_object().value();
      starts.push_back(caption.at("start_ms").to_int64().value());
      ends.push_back(starts.back() + caption.at("duration_ms").to_int64().value());
    }
    return object({{"mode", params["mode"]},
                   {"count", static_cast<std::int64_t>(captions->size())},
                   {"start_ms", std::ranges::min(starts)},
                   {"end_ms", std::ranges::max(ends)},
                   {"style", params["style"]}});
  }
  if (const auto ids =
          params.get("text_ids").and_then([](const rfl::Generic& list) { return list.to_array(); });
      ids && ids->size() > kMaxIds) {
    params["text_ids"] = rfl::Generic(std::to_string(ids->size()) + " texts");
  }
  return rfl::Generic(params);
}

std::string operation_lines(const std::vector<AppliedOperation>& operations) {
  if (operations.empty()) return "(none)";
  std::string lines;
  for (std::size_t i = 0; i < std::min(operations.size(), kMaxOperations); ++i) {
    if (i > 0) lines += "\n";
    lines +=
        "- " + operations[i].op + " " + json_text(short_params(operations[i]), JsonStyle::compact);
  }
  if (operations.size() > kMaxOperations) {
    lines += "\n…and " + std::to_string(operations.size() - kMaxOperations) + " more";
  }
  return lines;
}

}  // namespace

std::string build_revise_prompt(const ReviseRequest& request) {
  std::string prompt =
      "Revise your previous proposal. The current project is shown in the system prompt; make the "
      "whole edit again on it, changed to follow the feedback."
      "\n\nOriginal request:\n" +
      request.root_prompt + "\n\nYour previous reply:\n" + shorten(request.previous_reply) +
      "\n\nYour previous operations:\n" + operation_lines(request.previous_operations);
  if (request.stale) {
    prompt +=
        "\n\nNote: the project was edited after the previous proposal was made. Its operations "
        "were made against an older version, so their times and ids may not match the current "
        "project.";
  }
  prompt += "\n\nThe user's feedback (oldest first; follow all of it):";
  for (std::size_t i = 0; i < request.feedback.size(); ++i) {
    prompt += "\n" + std::to_string(i + 1) + ". " + request.feedback[i];
  }
  return prompt;
}

}  // namespace editor
