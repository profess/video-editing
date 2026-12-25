#include "agent/prompts/revise_prompt.hpp"

#include <algorithm>

#include "agent/json_text.hpp"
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

std::string operation_lines(const std::vector<AppliedOperation>& operations) {
  if (operations.empty()) return "(none)";
  std::string lines;
  for (std::size_t i = 0; i < std::min(operations.size(), kMaxOperations); ++i) {
    if (i > 0) lines += "\n";
    lines += "- " + operations[i].op + " " + json_text(operations[i].params, JsonStyle::compact);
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
