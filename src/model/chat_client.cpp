#include "model/chat_client.hpp"

#include <curl/curl.h>

#include <algorithm>
#include <memory>
#include <rfl/json.hpp>
#include <thread>
#include <utility>

#include "document/text.hpp"

namespace editor {

/// The parts of a chat completion we use. Not in the anonymous namespace: reflect-cpp can't read
/// such a struct inside std::optional.
namespace chat_json {
struct Function {
  std::string name;
  std::optional<std::string> arguments;
};
struct Call {
  std::string id;
  std::optional<Function> function;
};
struct Message {
  std::optional<std::string> content;
  std::optional<std::vector<Call>> tool_calls;
};
struct Choice {
  Message message;
};
struct Completion {
  std::vector<Choice> choices;
};
}  // namespace chat_json

namespace {

using std::chrono::duration_cast;
using std::chrono::milliseconds;
using std::chrono::steady_clock;

constexpr int kMaxRetries = 2;
/// What curl is given if the deadline is never.
constexpr milliseconds kLongest = std::chrono::hours(24);
constexpr std::size_t kMaxReplyBytes = std::size_t{16} * 1024 * 1024;
constexpr std::size_t kMaxErrorCharacters = 300;

struct Reply {
  long status = 0;   // 0 if the server could not be reached
  std::string body;  // or why not
};

std::size_t collect(char* data, std::size_t size, std::size_t count, void* out) {
  auto& body = *static_cast<std::string*>(out);
  if (body.size() + size * count > kMaxReplyBytes) return 0;  // makes curl fail the transfer
  body.append(data, size * count);
  return size * count;
}

/// curl calls this several times a second; anything but 0 ends the transfer.
int check_stop(void* stop, curl_off_t, curl_off_t, curl_off_t, curl_off_t) {
  return is_stopped(static_cast<const StopFlag*>(stop)) ? 1 : 0;
}

/// False if stopped meanwhile.
bool wait(milliseconds time, const StopFlag* stop) {
  const auto end = steady_clock::now() + time;
  while (!is_stopped(stop)) {
    const auto left = end - steady_clock::now();
    if (left <= left.zero()) return true;
    std::this_thread::sleep_for(std::min<steady_clock::duration>(left, milliseconds(50)));
  }
  return false;
}

Reply post(const ChatEndpoint& endpoint, const std::string& body, milliseconds timeout,
           const StopFlag* stop) {
  static const CURLcode ready = curl_global_init(CURL_GLOBAL_DEFAULT);
  const std::unique_ptr<CURL, decltype(&curl_easy_cleanup)> curl(curl_easy_init(),
                                                                 curl_easy_cleanup);
  if (ready != CURLE_OK || !curl) return {0, "could not start the HTTP client"};

  std::unique_ptr<curl_slist, decltype(&curl_slist_free_all)> headers(
      curl_slist_append(nullptr, "Content-Type: application/json"), curl_slist_free_all);
  // Appending to a list that isn't empty returns the same list.
  curl_slist_append(headers.get(), ("Authorization: Bearer " + endpoint.token).c_str());
  curl_slist_append(headers.get(), "Expect:");  // don't wait for "100 Continue"

  Reply reply;
  const std::string url = endpoint.base_url + "/chat/completions";
  curl_easy_setopt(curl.get(), CURLOPT_URL, url.c_str());
  curl_easy_setopt(curl.get(), CURLOPT_PROTOCOLS_STR, "http,https");
  curl_easy_setopt(curl.get(), CURLOPT_HTTPHEADER, headers.get());
  curl_easy_setopt(curl.get(), CURLOPT_POSTFIELDS, body.c_str());
  curl_easy_setopt(curl.get(), CURLOPT_POSTFIELDSIZE_LARGE, static_cast<curl_off_t>(body.size()));
  curl_easy_setopt(curl.get(), CURLOPT_WRITEFUNCTION, collect);
  curl_easy_setopt(curl.get(), CURLOPT_WRITEDATA, &reply.body);
  curl_easy_setopt(curl.get(), CURLOPT_TIMEOUT_MS, static_cast<long>(timeout.count()));
  curl_easy_setopt(curl.get(), CURLOPT_CONNECTTIMEOUT_MS,
                   static_cast<long>(endpoint.connect_timeout.count()));
  curl_easy_setopt(curl.get(), CURLOPT_XFERINFOFUNCTION, check_stop);
  curl_easy_setopt(curl.get(), CURLOPT_XFERINFODATA, stop);
  curl_easy_setopt(curl.get(), CURLOPT_NOPROGRESS, 0L);
  curl_easy_setopt(curl.get(), CURLOPT_NOSIGNAL, 1L);  // required when used from threads
  if (const CURLcode code = curl_easy_perform(curl.get()); code != CURLE_OK) {
    return {0, curl_easy_strerror(code)};
  }
  curl_easy_getinfo(curl.get(), CURLINFO_RESPONSE_CODE, &reply.status);
  return reply;
}

bool is_success(const Reply& reply) { return reply.status >= 200 && reply.status < 300; }

bool is_temporary(const Reply& reply) {
  return reply.status == 0 || reply.status == 408 || reply.status == 409 || reply.status == 429 ||
         reply.status >= 500;
}

std::string describe(const Reply& reply) {
  if (reply.status == 0) return "could not reach the model: " + reply.body;
  const std::string body =
      encode_utf8(decode_utf8(strip(reply.body)).substr(0, kMaxErrorCharacters));
  return "the model server answered HTTP " + std::to_string(reply.status) + ": " + body;
}

LlmResponse parse(const std::string& body) {
  auto completion = rfl::json::read<chat_json::Completion>(body);
  if (!completion) throw LlmError("the model server's answer is not a chat completion");
  if (completion->choices.empty()) throw LlmError("model returned no choices");
  chat_json::Message& message = completion->choices.front().message;
  LlmResponse response{std::move(message.content), {}};
  if (!message.tool_calls) return response;
  for (chat_json::Call& call : *message.tool_calls) {
    if (!call.function) continue;
    response.tool_calls.push_back({std::move(call.id), std::move(call.function->name),
                                   call.function->arguments.value_or("{}")});
  }
  return response;
}

}  // namespace

ChatClient::ChatClient(ChatEndpoint endpoint, const StopFlag* stop)
    : endpoint_(std::move(endpoint)), stop_(stop) {}

LlmResponse ChatClient::complete(const std::vector<Message>& messages,
                                 const std::vector<rfl::Generic>& tools, Deadline deadline) {
  rfl::Generic::Object request;
  request["model"] = rfl::Generic(endpoint_.model);
  request["messages"] = rfl::Generic(messages);
  if (!tools.empty()) {
    request["tools"] = rfl::Generic(tools);
    request["tool_choice"] = rfl::Generic("auto");
  }
  const auto body = [&] {
    rfl::Generic::Object full = request;
    if (takes_temperature_) full["temperature"] = rfl::Generic(std::int64_t{0});
    return rfl::json::write(full);
  };

  Reply reply{0, "out of time"};
  for (int attempt = 0; attempt <= kMaxRetries; ++attempt) {
    if (attempt > 0) {
      const auto delay = endpoint_.retry_delay * (1 << (attempt - 1));
      if (steady_clock::now() + delay >= deadline || !wait(delay, stop_)) break;
    }
    const auto left = duration_cast<milliseconds>(deadline - steady_clock::now());
    if (left <= milliseconds(0) || is_stopped(stop_)) break;
    reply = post(endpoint_, body(), std::min(left, kLongest), stop_);
    if (reply.status == 400 && reply.body.find("temperature") != std::string::npos &&
        takes_temperature_.exchange(false)) {
      --attempt;  // asked again at once, without it
      continue;
    }
    if (is_success(reply)) return parse(reply.body);
    if (!is_temporary(reply)) break;
  }
  throw LlmError(describe(reply));
}

}  // namespace editor
