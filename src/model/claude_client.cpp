#include "model/claude_client.hpp"

#include <algorithm>
#include <cstdint>
#include <rfl/json.hpp>
#include <string_view>
#include <utility>

#include "document/generic.hpp"
#include "model/chat_client.hpp"

namespace editor {

/// The parts of an event we use. Not in the anonymous namespace: reflect-cpp can't read such a
/// struct inside std::optional.
namespace claude_json {
struct Usage {
  std::optional<std::int64_t> input_tokens;
  std::optional<std::int64_t> cache_creation_input_tokens;
  std::optional<std::int64_t> cache_read_input_tokens;
  std::optional<std::int64_t> output_tokens;
};
struct Message {
  std::optional<Usage> usage;
};
struct Delta {
  std::optional<std::string> text;
  std::optional<std::string> partial_json;
  std::optional<std::string> thinking;
  std::optional<std::string> signature;
  /// Of thinking, since the last estimate.
  std::optional<std::int64_t> estimated_tokens;
};
struct Event {
  std::string type;
  std::optional<std::int64_t> index;
  std::optional<Message> message;
  std::optional<rfl::Generic> content_block;
  std::optional<Delta> delta;
  std::optional<Usage> usage;
  std::optional<rfl::Generic> error;
};
}  // namespace claude_json

namespace {

using Object = rfl::Generic::Object;
using rfl::Generic;

constexpr const char* kBeta = "anthropic-beta";
constexpr const char* kThinkingCount = "thinking-token-count-2026-05-13";
constexpr const char* kVersion = "anthropic-version: 2026-10-21";
/// Required. Thinking is part of it.
constexpr std::int64_t kMaxTokens = 32'000;

Object fields(const Generic& value) { return value.to_object().value_or(Object()); }

std::string text_of(const Object& object, const char* name) {
  const auto value = object.get(name);
  return value ? value->to_string().value_or("") : "";
}

Generic::Array list_of(const Object& object, const char* name) {
  const auto value = object.get(name);
  return value ? value->to_array().value_or(Generic::Array()) : Generic::Array();
}

/// A tool's arguments, which the model may have written wrong. Those who run the tool get the
/// text itself.
Generic input_of(const std::string& arguments) {
  const auto input = rfl::json::read<Generic>(arguments);
  return input && input->to_object() ? *input : Generic(Object());
}

// --- the answer ---

class ClaudeParser : public StreamParser {
 public:
  LlmResponse take() override {
    if (!answer_.usage) throw LlmError("the model returned no message");
    Generic::Array content;
    for (Block& block : blocks_) {
      if (block.type == "text" && block.text.empty()) continue;  // refused if sent back
      if (block.type == "text") block.content["text"] = Generic(block.text);
      if (block.type == "thinking") {
        block.content["thinking"] = Generic(block.text);
        block.content["signature"] = Generic(block.signature);
      }
      if (block.type == "tool_use") {
        ToolCall& call = answer_.tool_calls[block.call];
        block.content["input"] = input_of(call.arguments);
        if (call.arguments.empty()) call.arguments = "{}";
      }
      content.emplace_back(std::move(block.content));
    }
    if (!content.empty()) answer_.blocks = Generic(std::move(content));
    return std::move(answer_);
  }

 protected:
  void read(const std::string& json) override {
    const auto event = rfl::json::read<claude_json::Event>(json);
    if (!event) throw_no_completion();
    if (event->type == "error") fail(event->error.value_or(Generic()));
    if (event->type == "message_start") {
      count(event->message ? event->message->usage.value_or(claude_json::Usage())
                           : claude_json::Usage());
    }
    if (event->type == "message_delta" && event->usage) count(*event->usage);
    if (event->type == "message_stop") finished_ = true;
    if (!event->index) return;
    if (event->type == "content_block_start" && event->content_block) {
      begin(*event->index, *event->content_block);
    }
    if (event->type == "content_block_delta" && event->delta) add(*event->index, *event->delta);
  }

 private:
  struct Block {
    std::int64_t index = 0;
    std::string type;
    Object content;         // as it began
    std::string text;       // or thinking
    std::string signature;  // of thinking
    std::size_t call = 0;   // which tool call it is
  };

  /// The counts are totals of the answer so far. What an event leaves out stays.
  void count(const claude_json::Usage& usage) {
    newest_ = {.input_tokens = usage.input_tokens ? usage.input_tokens : newest_.input_tokens,
               .cache_creation_input_tokens = usage.cache_creation_input_tokens
                                                  ? usage.cache_creation_input_tokens
                                                  : newest_.cache_creation_input_tokens,
               .cache_read_input_tokens = usage.cache_read_input_tokens
                                              ? usage.cache_read_input_tokens
                                              : newest_.cache_read_input_tokens,
               .output_tokens = usage.output_tokens ? usage.output_tokens : newest_.output_tokens};
    const std::int64_t cached = newest_.cache_read_input_tokens.value_or(0);
    answer_.usage = TokenUsage{.sent = newest_.input_tokens.value_or(0) + cached +
                                       newest_.cache_creation_input_tokens.value_or(0),
                               .cached = cached,
                               .written = newest_.output_tokens.value_or(0)};
  }

  void begin(std::int64_t index, const Generic& content) {
    Block block{.index = index, .content = fields(content)};
    block.type = text_of(block.content, "type");
    if (block.type == "tool_use") {
      block.call = answer_.tool_calls.size();
      answer_.tool_calls.push_back(
          {text_of(block.content, "id"), text_of(block.content, "name"), ""});
    } else if (block.type != "text" && block.type != "thinking" &&
               block.type != "redacted_thinking") {
      return;
    }
    blocks_.push_back(std::move(block));
  }

  void add(std::int64_t index, const claude_json::Delta& delta) {
    const auto block = std::ranges::find(blocks_, index, &Block::index);
    if (block == blocks_.end()) return;
    thinking_tokens_ += delta.estimated_tokens.value_or(0);
    block->signature += delta.signature.value_or("");
    block->text += delta.thinking.value_or("");
    if (delta.text && !delta.text->empty()) {
      bytes_ += delta.text->size();
      block->text += *delta.text;
      answer_.content = answer_.content.value_or("") + *delta.text;
    }
    if (delta.partial_json && block->type == "tool_use") {
      bytes_ += delta.partial_json->size();
      answer_.tool_calls[block->call].arguments += *delta.partial_json;
    }
  }

  std::vector<Block> blocks_;
  claude_json::Usage newest_;
};

// --- the request ---

/// A text or a frame of a user message.
Generic translate_part(const Generic& part) {
  const Object given = fields(part);
  const auto image = given.get("image_url");
  if (!image) return part;
  // data:image/jpeg;base64,<data>
  const std::string url = text_of(fields(*image), "url");
  const std::size_t type = url.find(':') + 1;
  const std::size_t data = url.find(',') + 1;
  return object({{"type", "image"},
                 {"source", object({{"type", "base64"},
                                    {"media_type", url.substr(type, url.find(';') - type)},
                                    {"data", url.substr(data)}})}});
}

Generic::Array content_of(const Object& message) {
  const std::string role = text_of(message, "role");
  const std::string text = text_of(message, "content");
  if (role == "tool") {
    return {object({{"type", "tool_result"},
                    {"tool_use_id", text_of(message, "tool_call_id")},
                    {"content", text}})};
  }
  Generic::Array content = list_of(message, "blocks");
  if (!content.empty()) return content;
  for (const Generic& part : list_of(message, "content")) content.push_back(translate_part(part));
  if (!text.empty()) content.push_back(text_part(text));
  for (const Generic& call : list_of(message, "tool_calls")) {
    const Object function = fields(fields(call).get("function").value_or(Generic()));
    content.push_back(object({{"type", "tool_use"},
                              {"id", text_of(fields(call), "id")},
                              {"name", text_of(function, "name")},
                              {"input", input_of(text_of(function, "arguments"))}}));
  }
  return content;
}

/// Without the system message. Tool results and frames come from the user there, and what follows
/// each other from the same side is one message.
Generic translate_messages(const std::vector<Message>& messages) {
  std::vector<std::pair<std::string, Generic::Array>> merged;
  for (const Message& message : messages) {
    const Object given = fields(message);
    const std::string role = text_of(given, "role");
    if (role == "system") continue;
    const std::string side = role == "assistant" ? "assistant" : "user";
    if (merged.empty() || merged.back().first != side) merged.push_back({side, {}});
    std::ranges::move(content_of(given), std::back_inserter(merged.back().second));
  }
  Generic::Array all;
  for (auto& [role, content] : merged) {
    all.push_back(object({{"role", role}, {"content", std::move(content)}}));
  }
  return Generic(std::move(all));
}

Generic translate_tool(const Generic& tool) {
  const Object function = fields(fields(tool).get("function").value_or(Generic()));
  return object({{"name", text_of(function, "name")},
                 {"description", text_of(function, "description")},
                 {"input_schema", function.get("parameters").value_or(Generic(Object()))}});
}

}  // namespace

std::unique_ptr<StreamParser> make_claude_parser() { return std::make_unique<ClaudeParser>(); }

ClaudeClient::ClaudeClient(ChatEndpoint endpoint, const StopFlag* stop)
    : StreamingClient(std::move(endpoint), {kBeta}, stop) {}

std::unique_ptr<StreamParser> ClaudeClient::parser() const { return make_claude_parser(); }

HttpRequest ClaudeClient::request(const std::vector<Message>& messages,
                                  const std::vector<rfl::Generic>& tools,
                                  const Parts& parts) const {
  Object body;
  body["model"] = Generic(endpoint().model);
  body["max_tokens"] = Generic(kMaxTokens);
  body["stream"] = Generic(true);
  for (const Message& message : messages) {
    const Object given = fields(message);
    if (text_of(given, "role") == "system") body["system"] = Generic(text_of(given, "content"));
  }
  if (!tools.empty()) {
    Generic::Array translated;
    for (const Generic& tool : tools) translated.push_back(translate_tool(tool));
    body["tools"] = Generic(std::move(translated));
    // Only a conversation is sent again. Writing to the cache costs extra.
    body["cache_control"] = object({{"type", "ephemeral"}});
  }
  body["messages"] = translate_messages(messages);

  HttpRequest request{.url = endpoint().base_url + "/messages",
                      .headers = {kVersion},
                      .body = rfl::json::write(body)};
  if (parts.contains(kBeta)) {
    request.headers.push_back(std::string(kBeta) + ": " + kThinkingCount);
  }
  return request;
}

std::unique_ptr<LlmClient> make_client(ChatEndpoint endpoint, const StopFlag* stop) {
  if ((endpoint.base_url + "/").starts_with("https://api.anthropic.com/")) {
    return std::make_unique<ClaudeClient>(std::move(endpoint), stop);
  }
  return std::make_unique<ChatClient>(std::move(endpoint), stop);
}

}  // namespace editor
