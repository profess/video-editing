// What all model servers have in common: a request over HTTP whose answer arrives in pieces,
// stopping it, and asking again.
#pragma once

#include <atomic>
#include <chrono>
#include <deque>
#include <initializer_list>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "model/llm.hpp"
#include "model/stop.hpp"
#include "model/stream_parser.hpp"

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

struct HttpRequest {
  std::string url;
  /// Besides the token and the type of the body.
  std::vector<std::string> headers;
  std::string body;
};

class StreamingClient : public LlmClient {
 public:
  /// Retries twice when the server is busy, failing or can't be reached, or if its answer breaks
  /// off.
  LlmResponse complete(const std::vector<Message>& messages, const std::vector<rfl::Generic>& tools,
                       Deadline deadline, const OnWriting& on_writing) override;

 protected:
  /// Names of parts of a request.
  using Parts = std::set<std::string>;

  /// `optional` are parts that some servers refuse. They are left out from then on. `stop` ends a
  /// request early, with an LlmError.
  StreamingClient(ChatEndpoint endpoint, std::initializer_list<const char*> optional,
                  const StopFlag* stop);

  /// `parts` are the optional ones to send.
  virtual HttpRequest request(const std::vector<Message>& messages,
                              const std::vector<rfl::Generic>& tools, const Parts& parts) const = 0;
  virtual std::unique_ptr<StreamParser> parser() const = 0;

  const ChatEndpoint& endpoint() const { return endpoint_; }

 private:
  struct Optional {
    explicit Optional(const char* name) : name(name) {}
    std::string name;
    /// Captions are asked for from several threads.
    std::atomic<bool> sent = true;
  };

  Parts parts_to_send() const;
  /// The server refused one of `parts` that were sent: it is left out from now on.
  bool leave_out_refused(const Parts& parts, const std::string& answer);

  ChatEndpoint endpoint_;
  std::deque<Optional> optional_;
  const StopFlag* stop_;
};

}  // namespace editor
