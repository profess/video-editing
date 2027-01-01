// Puts a streamed answer together, whatever pieces it arrives in. No network, no threads.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

#include "model/llm.hpp"

namespace editor {

/// Reads the lines of a stream of server-sent events. What a chunk means is up to the API.
class StreamParser {
 public:
  StreamParser() = default;
  virtual ~StreamParser() = default;
  StreamParser(const StreamParser&) = delete;
  StreamParser& operator=(const StreamParser&) = delete;

  /// Any piece of the stream; lines may be cut anywhere. Returns whether at least one chunk was
  /// read. Throws LlmError if this is no stream.
  bool feed(std::string_view bytes);
  /// Nothing more comes: reads what is left as a last line. Throws if it was no stream at all.
  void end();
  /// What the server said went wrong in the middle of the answer; empty if nothing.
  const std::string& error() const { return error_; }
  /// The answer is whole.
  bool finished() const { return finished_; }
  /// Everything so far.
  Writing writing(int attempt) const { return {answer_, bytes_, thinking_tokens_, attempt}; }
  /// The whole answer. Throws LlmError if the server gave none.
  virtual LlmResponse take() = 0;

 protected:
  /// One chunk, as JSON.
  virtual void read(const std::string& json) = 0;
  /// Keeps what an error object of the server says.
  void fail(const rfl::Generic& error);

  LlmResponse answer_;
  std::size_t bytes_ = 0;
  std::int64_t thinking_tokens_ = 0;
  bool finished_ = false;

 private:
  /// Returns whether it held a chunk.
  bool read_line(std::string_view line);

  std::string rest_;  // a line that isn't whole yet
  std::string error_;
  bool is_stream_ = false;
};

/// The answer is none of the kind that was asked for.
[[noreturn]] void throw_no_completion();

/// At most 300 characters of a text from the server, for an error message.
std::string shortened(const std::string& text);

}  // namespace editor
