#include "model/chat_client.hpp"

#include <algorithm>
#include <cstdint>
#include <rfl/json.hpp>
#include <utility>

#include "document/generic.hpp"

namespace editor {

/// The parts of a chunk we use. Not in the anonymous namespace: reflect-cpp can't read such a
/// struct inside std::optional.
namespace chat_json {
struct Function {
  std::optional<std::string> name;
  std::optional<std::string> arguments;
};
struct Call {
  std::optional<std::int64_t> index;
  std::optional<std::string> id;
  std::optional<Function> function;
};
struct Delta {
  std::optional<std::string> content;
  std::optional<std::vector<Call>> tool_calls;
  /// Thinking, under the two names that servers use.
  std::optional<std::string> reasoning;
  std::optional<std::string> reasoning_content;
};
struct Choice {
  std::optional<Delta> delta;
  std::optional<std::string> finish_reason;
};
struct SentDetails {
  std::optional<std::int64_t> cached_tokens;
};
struct Usage {
  std::optional<std::int64_t> prompt_tokens;
  std::optional<std::int64_t> completion_tokens;
  std::optional<SentDetails> prompt_tokens_details;
};
struct Chunk {
  std::optional<std::vector<Choice>> choices;
  std::optional<Usage> usage;
  std::optional<rfl::Generic> error;
};
}  // namespace chat_json

namespace {

class ChatParser : public StreamParser {
 public:
  LlmResponse take() override {
    if (!has_choice_) throw LlmError("model returned no choices");
    for (ToolCall& call : answer_.tool_calls) {
      if (call.arguments.empty()) call.arguments = "{}";
    }
    return std::move(answer_);
  }

 protected:
  void read(const std::string& json) override {
    const auto chunk = rfl::json::read<chat_json::Chunk>(json);
    if (!chunk) throw_no_completion();
    if (chunk->error && !chunk->error->is_null()) fail(*chunk->error);
    if (chunk->usage) {
      const auto& details = chunk->usage->prompt_tokens_details;
      answer_.usage = TokenUsage{.sent = chunk->usage->prompt_tokens.value_or(0),
                                 .cached = details ? details->cached_tokens.value_or(0) : 0,
                                 .written = chunk->usage->completion_tokens.value_or(0)};
    }
    if (!chunk->choices || chunk->choices->empty()) return;
    has_choice_ = true;
    const chat_json::Choice& choice = chunk->choices->front();
    if (choice.finish_reason) finished_ = true;
    if (!choice.delta) return;
    const chat_json::Delta& delta = *choice.delta;
    bytes_ += (delta.reasoning ? delta.reasoning : delta.reasoning_content).value_or("").size();
    if (delta.content && !delta.content->empty()) {
      bytes_ += delta.content->size();
      answer_.content = answer_.content.value_or("") + *delta.content;
    }
    if (!delta.tool_calls) return;
    for (const chat_json::Call& piece : *delta.tool_calls) add(piece);
  }

 private:
  /// The call that a piece belongs to. Its index comes from the server, so it is only compared.
  ToolCall& call_of(const chat_json::Call& piece) {
    auto& calls = answer_.tool_calls;
    const auto known = std::ranges::find(indexes_, piece.index);
    if (piece.index && known != indexes_.end()) {
      return calls[static_cast<std::size_t>(known - indexes_.begin())];
    }
    if (!piece.index && !piece.id && !calls.empty()) return calls.back();
    indexes_.push_back(piece.index);
    return calls.emplace_back();
  }

  void add(const chat_json::Call& piece) {
    ToolCall& call = call_of(piece);
    if (piece.id && call.id.empty()) call.id = *piece.id;
    if (!piece.function) return;
    if (piece.function->name && call.name.empty()) call.name = *piece.function->name;
    const std::string arguments = piece.function->arguments.value_or("");
    bytes_ += arguments.size();
    call.arguments += arguments;
  }

  bool has_choice_ = false;
  std::vector<std::optional<std::int64_t>> indexes_;  // of each tool call
};

}  // namespace

std::unique_ptr<StreamParser> make_chat_parser() { return std::make_unique<ChatParser>(); }

ChatClient::ChatClient(ChatEndpoint endpoint, const StopFlag* stop)
    : StreamingClient(std::move(endpoint), {"temperature", "stream_options"}, stop) {}

std::unique_ptr<StreamParser> ChatClient::parser() const { return make_chat_parser(); }

HttpRequest ChatClient::request(const std::vector<Message>& messages,
                                const std::vector<rfl::Generic>& tools, const Parts& parts) const {
  rfl::Generic::Object body;
  body["model"] = rfl::Generic(endpoint().model);
  body["messages"] = rfl::Generic(messages);
  if (!tools.empty()) {
    body["tools"] = rfl::Generic(tools);
    body["tool_choice"] = rfl::Generic("auto");
  }
  body["stream"] = rfl::Generic(true);
  if (parts.contains("stream_options")) body["stream_options"] = object({{"include_usage", true}});
  if (parts.contains("temperature")) body["temperature"] = rfl::Generic(std::int64_t{0});
  return {.url = endpoint().base_url + "/chat/completions", .body = rfl::json::write(body)};
}

}  // namespace editor
