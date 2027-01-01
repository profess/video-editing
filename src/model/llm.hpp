// The language model as the agent sees it: OpenAI-style chat messages in, a reply out.
#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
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

/// Tokens of one or more model calls.
struct TokenUsage {
  std::int64_t sent = 0;
  /// Part of `sent` that the server had in its cache. 0 also if it doesn't say.
  std::int64_t cached = 0;
  /// Thinking included.
  std::int64_t written = 0;
  /// At least a part is an estimate.
  bool estimated = false;

  /// What the server had to work through: without what it had in its cache.
  std::int64_t fresh() const { return sent - cached + written; }
  TokenUsage& operator+=(const TokenUsage& other);
  bool operator==(const TokenUsage&) const = default;
};

struct LlmResponse {
  std::optional<std::string> content;
  std::vector<ToolCall> tool_calls;
  /// Absent if the server doesn't say.
  std::optional<TokenUsage> usage = std::nullopt;
  /// The answer as the server sent it, if it has to go back like that (`ClaudeClient`).
  std::optional<rfl::Generic> blocks = std::nullopt;
};

/// An answer while it arrives.
struct Writing {
  const LlmResponse& so_far;
  /// Of the text, tool calls and thinking that came in this attempt.
  std::size_t bytes = 0;
  /// Thinking of which only the number of tokens came, as the server estimates it.
  std::int64_t thinking_tokens = 0;
  /// Counts up when the client asks again within one `complete`. The others then begin at 0.
  int attempt = 0;
};
using OnWriting = std::function<void(const Writing&)>;

/// A chat message, in the JSON of the OpenAI chat completions API.
using Message = rfl::Generic;

struct LlmClient {
  virtual ~LlmClient() = default;
  /// One chat completion. Without tools the request has no tool fields at all. Gives up at the
  /// deadline. Throws LlmError. May be called from several threads at once.
  ///
  /// `on_writing` may be empty. It is called on this thread whenever more of the answer came.
  virtual LlmResponse complete(const std::vector<Message>& messages,
                               const std::vector<rfl::Generic>& tools, Deadline deadline,
                               const OnWriting& on_writing) = 0;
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
