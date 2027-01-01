#include "model/streaming_client.hpp"

#include <curl/curl.h>

#include <algorithm>
#include <exception>
#include <thread>
#include <utility>

namespace editor {
namespace {

using std::chrono::duration_cast;
using std::chrono::milliseconds;
using std::chrono::steady_clock;

constexpr int kMaxRetries = 2;
constexpr std::size_t kMaxReplyBytes = std::size_t{16} * 1024 * 1024;
/// What curl is given if the deadline is never.
constexpr milliseconds kLongest = std::chrono::hours(24);

bool is_success(long status) { return status >= 200 && status < 300; }

/// Where the bytes of one answer go.
struct Receiver {
  CURL* curl;
  StreamParser& parser;
  const OnWriting& on_writing;
  int attempt;
  std::size_t received = 0;
  std::string body;            // only of an answer that isn't a success
  std::exception_ptr failure;  // from the parser or `on_writing`
};

long status_of(CURL* curl) {
  long status = 0;
  curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
  return status;
}

/// Called by curl, which is C: no exception may leave it. Anything but the size ends the transfer.
std::size_t receive(char* data, std::size_t size, std::size_t count, void* out) {
  auto& receiver = *static_cast<Receiver*>(out);
  const std::size_t length = size * count;
  receiver.received += length;
  if (receiver.received > kMaxReplyBytes) return 0;
  try {
    if (!is_success(status_of(receiver.curl))) {
      receiver.body.append(data, length);
    } else if (receiver.parser.feed({data, length}) && receiver.on_writing) {
      receiver.on_writing(receiver.parser.writing(receiver.attempt));
    }
  } catch (...) {
    receiver.failure = std::current_exception();
    return 0;
  }
  return length;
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

struct Reply {
  long status = 0;  // 0 if the server could not be reached
  std::string body;
  /// Why the transfer ended early; empty if it didn't.
  std::string problem;
};

/// Throws what the parser or `on_writing` threw.
Reply post(const ChatEndpoint& endpoint, const HttpRequest& request, StreamParser& parser,
           const OnWriting& on_writing, int attempt, milliseconds timeout, const StopFlag* stop) {
  static const CURLcode ready = curl_global_init(CURL_GLOBAL_DEFAULT);
  const std::unique_ptr<CURL, decltype(&curl_easy_cleanup)> curl(curl_easy_init(),
                                                                 curl_easy_cleanup);
  if (ready != CURLE_OK || !curl)
    return {.status = 0, .body = {}, .problem = "could not start the HTTP client"};

  std::unique_ptr<curl_slist, decltype(&curl_slist_free_all)> headers(
      curl_slist_append(nullptr, "Content-Type: application/json"), curl_slist_free_all);
  // Appending to a list that isn't empty returns the same list.
  curl_slist_append(headers.get(), ("Authorization: Bearer " + endpoint.token).c_str());
  curl_slist_append(headers.get(), "Expect:");  // don't wait for "100 Continue"
  for (const std::string& header : request.headers) {
    curl_slist_append(headers.get(), header.c_str());
  }

  Receiver receiver{.curl = curl.get(),
                    .parser = parser,
                    .on_writing = on_writing,
                    .attempt = attempt,
                    .body = {},
                    .failure = {}};
  curl_easy_setopt(curl.get(), CURLOPT_URL, request.url.c_str());
  curl_easy_setopt(curl.get(), CURLOPT_PROTOCOLS_STR, "http,https");
  curl_easy_setopt(curl.get(), CURLOPT_HTTPHEADER, headers.get());
  curl_easy_setopt(curl.get(), CURLOPT_POSTFIELDS, request.body.c_str());
  curl_easy_setopt(curl.get(), CURLOPT_POSTFIELDSIZE_LARGE,
                   static_cast<curl_off_t>(request.body.size()));
  curl_easy_setopt(curl.get(), CURLOPT_WRITEFUNCTION, receive);
  curl_easy_setopt(curl.get(), CURLOPT_WRITEDATA, &receiver);
  curl_easy_setopt(curl.get(), CURLOPT_TIMEOUT_MS, static_cast<long>(timeout.count()));
  curl_easy_setopt(curl.get(), CURLOPT_CONNECTTIMEOUT_MS,
                   static_cast<long>(endpoint.connect_timeout.count()));
  curl_easy_setopt(curl.get(), CURLOPT_XFERINFOFUNCTION, check_stop);
  curl_easy_setopt(curl.get(), CURLOPT_XFERINFODATA, stop);
  curl_easy_setopt(curl.get(), CURLOPT_NOPROGRESS, 0L);
  curl_easy_setopt(curl.get(), CURLOPT_NOSIGNAL, 1L);  // required when used from threads
  const CURLcode code = curl_easy_perform(curl.get());
  if (receiver.failure) std::rethrow_exception(receiver.failure);
  return {.status = status_of(curl.get()),
          .body = std::move(receiver.body),
          .problem = code == CURLE_OK ? "" : curl_easy_strerror(code)};
}

/// Asking again can help.
bool is_temporary(const Reply& reply) {
  return !reply.problem.empty() || is_success(reply.status) || reply.status == 408 ||
         reply.status == 409 || reply.status == 429 || reply.status >= 500;
}

/// Why there is no answer.
std::string describe(const Reply& reply, const std::string& server_error) {
  if (reply.status == 0) return "could not reach the model: " + reply.problem;
  if (!is_success(reply.status)) {
    return "the model server answered HTTP " + std::to_string(reply.status) + ": " +
           shortened(reply.body);
  }
  if (!server_error.empty()) return "the model server answered with an error: " + server_error;
  return "the model's answer broke off";
}

}  // namespace

StreamingClient::StreamingClient(ChatEndpoint endpoint, std::initializer_list<const char*> optional,
                                 const StopFlag* stop)
    : endpoint_(std::move(endpoint)), stop_(stop) {
  for (const char* name : optional) optional_.emplace_back(name);
}

StreamingClient::Parts StreamingClient::parts_to_send() const {
  Parts parts;
  for (const Optional& part : optional_) {
    if (part.sent) parts.insert(part.name);
  }
  return parts;
}

bool StreamingClient::leave_out_refused(const Parts& parts, const std::string& answer) {
  for (Optional& part : optional_) {
    if (!parts.contains(part.name) || answer.find(part.name) == std::string::npos) continue;
    part.sent = false;
    return true;
  }
  return false;
}

LlmResponse StreamingClient::complete(const std::vector<Message>& messages,
                                      const std::vector<rfl::Generic>& tools, Deadline deadline,
                                      const OnWriting& on_writing) {
  std::string failure = "could not reach the model: out of time";
  int retries = 0;
  for (int attempt = 0;; ++attempt) {
    const auto left = duration_cast<milliseconds>(deadline - steady_clock::now());
    if (left <= milliseconds(0) || is_stopped(stop_)) break;
    const Parts parts = parts_to_send();
    const std::unique_ptr<StreamParser> answer = parser();
    const Reply reply = post(endpoint_, request(messages, tools, parts), *answer, on_writing,
                             attempt, std::min(left, kLongest), stop_);
    if (is_success(reply.status)) {
      if (reply.problem.empty()) answer->end();
      if (answer->finished() && answer->error().empty()) return answer->take();
    } else if ((reply.status == 400 || reply.status == 422) &&
               leave_out_refused(parts, reply.body)) {
      continue;  // asked again at once, without it
    }
    failure = describe(reply, answer->error());
    if (!is_temporary(reply) || retries == kMaxRetries) break;
    const auto delay = endpoint_.retry_delay * (1 << retries++);
    if (steady_clock::now() + delay >= deadline || !wait(delay, stop_)) break;
  }
  throw LlmError(failure);
}

}  // namespace editor
