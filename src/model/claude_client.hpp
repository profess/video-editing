// LlmClient for Anthropic's own API. Unlike its OpenAI-compatible address it says how many tokens
// Claude has thought so far, and it caches the prompt (plan 30, step e).
#pragma once

#include <memory>
#include <vector>

#include "model/streaming_client.hpp"

namespace editor {

/// Takes the same messages as `ChatClient` and translates them.
class ClaudeClient : public StreamingClient {
 public:
  /// `stop` ends a request early, with an LlmError.
  explicit ClaudeClient(ChatEndpoint endpoint, const StopFlag* stop = nullptr);

 protected:
  HttpRequest request(const std::vector<Message>& messages, const std::vector<rfl::Generic>& tools,
                      const Parts& parts) const override;
  std::unique_ptr<StreamParser> parser() const override;
};

/// The events of a streamed message.
std::unique_ptr<StreamParser> make_claude_parser();

/// The client for a server, by its address.
std::unique_ptr<LlmClient> make_client(ChatEndpoint endpoint, const StopFlag* stop = nullptr);

}  // namespace editor
