#include "model/stream_parser.hpp"

#include <algorithm>
#include <array>
#include <rfl/json.hpp>

#include "document/text.hpp"

namespace editor {
namespace {

constexpr std::size_t kMaxErrorCharacters = 300;
constexpr std::string_view kData = "data:";

/// Every line of a stream is empty, a comment, or begins with one of these.
bool is_stream_line(std::string_view line) {
  constexpr std::array<std::string_view, 5> starts = {":", kData, "event:", "id:", "retry:"};
  return std::ranges::any_of(starts, [&](auto start) { return line.starts_with(start); });
}

}  // namespace

void throw_no_completion() { throw LlmError("the model server's answer is not a chat completion"); }

std::string shortened(const std::string& text) {
  return encode_utf8(decode_utf8(strip(text)).substr(0, kMaxErrorCharacters));
}

bool StreamParser::feed(std::string_view bytes) {
  bool found = false;
  for (std::size_t end = bytes.find('\n'); end != std::string_view::npos; end = bytes.find('\n')) {
    rest_.append(bytes.substr(0, end));
    bytes.remove_prefix(end + 1);
    const std::string line = std::exchange(rest_, {});
    found = read_line(line) || found;
  }
  rest_.append(bytes);
  return found;
}

void StreamParser::end() {
  const std::string line = std::exchange(rest_, {});
  try {
    read_line(line);
  } catch (const LlmError&) {
    // A stream that stops within a chunk broke off; anything else never was one.
    if (!line.starts_with(kData)) throw;
  }
}

bool StreamParser::read_line(std::string_view line) {
  if (line.ends_with('\r')) line.remove_suffix(1);
  if (line.empty()) return false;
  if (!is_stream_ && !is_stream_line(line)) throw_no_completion();
  is_stream_ = true;
  if (!line.starts_with(kData)) return false;
  line.remove_prefix(kData.size());
  if (line.starts_with(' ')) line.remove_prefix(1);
  if (line == "[DONE]") {
    finished_ = true;
  } else {
    read(std::string(line));
  }
  return true;
}

void StreamParser::fail(const rfl::Generic& error) {
  const auto fields = error.to_object();
  const auto message = fields ? fields->get("message") : rfl::error("no object");
  const auto text = message ? message->to_string() : error.to_string();
  error_ = shortened(text ? *text : rfl::json::write(error));
  if (error_.empty()) error_ = "unknown error";
}

}  // namespace editor
