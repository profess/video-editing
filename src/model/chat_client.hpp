// LlmClient for any OpenAI-compatible chat completions endpoint.
#pragma once

#include <memory>
#include <vector>

#include "model/streaming_client.hpp"

namespace editor {

/// Asks for the steadiest answers (temperature 0), unless the model refuses that setting.
class ChatClient : public StreamingClient {
 public:
  /// `stop` ends a request early, with an LlmError.
  explicit ChatClient(ChatEndpoint endpoint, const StopFlag* stop = nullptr);

 protected:
  HttpRequest request(const std::vector<Message>& messages, const std::vector<rfl::Generic>& tools,
                      const Parts& parts) const override;
  std::unique_ptr<StreamParser> parser() const override;
};

/// The chunks of a streamed chat completion.
std::unique_ptr<StreamParser> make_chat_parser();

}  // namespace editor
