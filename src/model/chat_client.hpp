// LlmClient over HTTP: any OpenAI-compatible chat completions endpoint. In development that is
// the model provider itself; released apps talk to the gateway, which holds the key (plans/12 D4).
#pragma once

#include <atomic>
#include <chrono>
#include <string>
#include <vector>

#include "model/llm.hpp"
#include "model/stop.hpp"

namespace editor {

struct ChatEndpoint {
  /// Up to and including the version, e.g. `https://host/v1`.
  std::string base_url;
  /// Sent as a bearer token. Never logged or put in an error message.
  std::string token;
  std::string model;
  /// For reaching the server. Its answer may take until the deadline: a model can think for
  /// minutes, and asking again would only begin the same answer anew.
  std::chrono::milliseconds connect_timeout{10'000};
  /// Wait before the first retry; doubles for the next one.
  std::chrono::milliseconds retry_delay{500};
};

class ChatClient : public LlmClient {
 public:
  /// `stop` ends a request early, with an LlmError.
  explicit ChatClient(ChatEndpoint endpoint, const StopFlag* stop = nullptr);

  /// Asks for the steadiest answers (temperature 0), unless the model refuses that setting.
  /// Retries twice when the server is busy, failing or can't be reached.
  LlmResponse complete(const std::vector<Message>& messages, const std::vector<rfl::Generic>& tools,
                       Deadline deadline) override;

 private:
  ChatEndpoint endpoint_;
  const StopFlag* stop_;
  /// Captions are asked for from several threads.
  std::atomic<bool> takes_temperature_ = true;
};

}  // namespace editor
