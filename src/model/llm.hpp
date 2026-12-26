// The language model as the agent sees it: OpenAI-style chat messages in, a reply out.
#pragma once

#include <chrono>
#include <optional>
#include <rfl.hpp>
#include <stdexcept>
#include <string>
#include <vector>

namespace editor {

using Deadline = std::chrono::steady_clock::time_point;

/// The model could not be reached or gave an unusable response.
struct LlmError : std::runtime_error {
  using std::runtime_error::runtime_error;
};

struct ToolCall {
  std::string id;
  std::string name;
  /// JSON text exactly as the model wrote it: untrusted, maybe not even JSON.
  std::string arguments;
};

struct LlmResponse {
  std::optional<std::string> content;
  std::vector<ToolCall> tool_calls;
};

/// A chat message, in the JSON of the OpenAI chat completions API.
using Message = rfl::Generic;

struct LlmClient {
  virtual ~LlmClient() = default;
  /// One chat completion. Without tools the request has no tool fields at all. Gives up at the
  /// deadline. Throws LlmError. May be called from several threads at once.
  virtual LlmResponse complete(const std::vector<Message>& messages,
                               const std::vector<rfl::Generic>& tools, Deadline deadline) = 0;
};

Message text_message(const std::string& role, const std::string& text);

/// One part of a message with images: a label or prompt, or a JPEG.
rfl::Generic text_part(const std::string& text);
rfl::Generic image_part(const std::string& jpeg);
Message parts_message(std::vector<rfl::Generic> parts);

/// The reply as the message that goes back to the model with the tool results.
Message assistant_message(const LlmResponse& response);
Message tool_message(const std::string& call_id, const std::string& result);

}  // namespace editor
