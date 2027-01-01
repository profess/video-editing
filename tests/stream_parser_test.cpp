// Putting streamed answers together, for both kinds of server.
#include "model/stream_parser.hpp"

#include <gtest/gtest.h>

#include <functional>
#include <memory>
#include <nlohmann/json.hpp>
#include <string>
#include <vector>

#include "model/chat_client.hpp"
#include "model/claude_client.hpp"
#include "support.hpp"

namespace {

using editor::LlmResponse;
using editor::StreamParser;
using editor::TokenUsage;
using nlohmann::json;
using Make = std::function<std::unique_ptr<StreamParser>()>;

std::string stream(const std::vector<std::string>& chunks, const std::string& line_end = "\n") {
  std::string text;
  for (const std::string& chunk : chunks) text += "data: " + chunk + line_end + line_end;
  return text;
}

LlmResponse parse(const Make& make, const std::string& text, std::size_t piece) {
  const auto parser = make();
  for (std::size_t i = 0; i < text.size(); i += piece) parser->feed(text.substr(i, piece));
  parser->end();
  EXPECT_TRUE(parser->finished());
  EXPECT_EQ(parser->error(), "");
  return parser->take();
}

/// Checks the answer however the stream is cut, and with both line ends.
void check(const Make& make, const std::vector<std::string>& chunks,
           const std::function<void(const LlmResponse&)>& expect) {
  for (const char* line_end : {"\n", "\r\n"}) {
    const std::string text = ": hello\n" + stream(chunks, line_end);
    for (const std::size_t piece : {text.size(), std::size_t{1}, std::size_t{7}}) {
      SCOPED_TRACE(piece);
      expect(parse(make, text, piece));
    }
  }
}

std::string delta(const std::string& fields) {
  return R"({"choices": [{"index": 0, "delta": {)" + fields + R"(}, "finish_reason": null}]})";
}
std::string tool(const std::string& piece) { return delta(R"("tool_calls": [{)" + piece + "}]"); }

TEST(ChatStream, PutsTextAndToolCallsTogether) {
  const std::vector<std::string> chunks = {
      delta(R"("role": "assistant", "content": "")"),
      delta(R"("reasoning": "Hmm, ids.")"),
      delta(R"("content": "Cutting “it”")"),
      delta(R"("content": ".")"),
      tool(R"("index": 0, "id": "a", "type": "function", "function": {"name": "cut"})"),
      tool(R"("index": 1000000000, "id": "b", "function": {"name": "look", "arguments": ""})"),
      tool(R"("index": 0, "function": {"arguments": "{\"x\": "})"),
      tool(R"("index": 0, "function": {"arguments": "1}"})"),
      R"({"choices": [{"delta": {}, "finish_reason": "tool_calls"}]})",
      R"({"choices": [], "usage": {"prompt_tokens": 148, "completion_tokens": 247,
          "prompt_tokens_details": {"cached_tokens": 128}}})",
      "[DONE]"};
  std::vector<std::string> flat = chunks;
  flat[9].erase(flat[9].find('\n'), 1);
  check(editor::make_chat_parser, flat, [](const LlmResponse& answer) {
    EXPECT_EQ(answer.content, "Cutting “it”.");
    ASSERT_EQ(answer.tool_calls.size(), 2U);
    EXPECT_EQ(answer.tool_calls[0].id, "a");
    EXPECT_EQ(answer.tool_calls[0].name, "cut");
    EXPECT_EQ(answer.tool_calls[0].arguments, R"({"x": 1})");
    EXPECT_EQ(answer.tool_calls[1].name, "look");
    EXPECT_EQ(answer.tool_calls[1].arguments, "{}");
    EXPECT_EQ(answer.usage, (TokenUsage{.sent = 148, .cached = 128, .written = 247}));
  });
}

TEST(ChatStream, DoesWithoutIndexesAndUsage) {
  check(editor::make_chat_parser,
        {tool(R"("id": "a", "function": {"name": "cut", "arguments": "{\"x\""})"),
         tool(R"("function": {"arguments": ": 1}"})"),
         tool(R"("id": "b", "function": {"name": "look", "arguments": "{}"})"),
         R"({"choices": [{"delta": {}, "finish_reason": "stop"}], "usage": null})"},
        [](const LlmResponse& answer) {
          EXPECT_FALSE(answer.content);
          EXPECT_FALSE(answer.usage);
          ASSERT_EQ(answer.tool_calls.size(), 2U);
          EXPECT_EQ(answer.tool_calls[0].arguments, R"({"x": 1})");
          EXPECT_EQ(answer.tool_calls[1].id, "b");
        });
}

TEST(ChatStream, CountsThinkingAndSaysWhenThereIsNews) {
  const auto parser = editor::make_chat_parser();
  const std::string line = stream({delta(R"("reasoning_content": "12345")")});
  EXPECT_FALSE(parser->feed(": ping\n"));
  EXPECT_FALSE(parser->feed(line.substr(0, 20)));
  EXPECT_TRUE(parser->feed(line.substr(20)));
  EXPECT_EQ(parser->writing(2).bytes, 5U);
  EXPECT_EQ(parser->writing(2).attempt, 2);
  EXPECT_FALSE(parser->writing(2).so_far.content);
  EXPECT_FALSE(parser->finished());
}

TEST(ChatStream, ReadsALastLineWithoutItsEnd) {
  const auto parser = editor::make_chat_parser();
  parser->feed(stream({R"({"choices": [{"delta": {"content": "Hi"}, "finish_reason": "stop"}]})"}) +
               R"(data: {"choices": [], "usage": {"prompt_tokens": 7}})");
  parser->end();
  EXPECT_EQ(parser->take().usage->sent, 7);
}

TEST(ChatStream, TellsABrokenStreamFromNone) {
  const auto broken = editor::make_chat_parser();
  broken->feed(stream({delta(R"("content": "Hi")")}) + R"(data: {"choi)");
  EXPECT_NO_THROW(broken->end());
  EXPECT_FALSE(broken->finished());

  for (const char* text : {"<html>", R"({"choices": [{"message": {"content": "Hi"}}]})"}) {
    const auto parser = editor::make_chat_parser();
    parser->feed(text);
    EXPECT_THROW(parser->end(), editor::LlmError) << text;
  }
  EXPECT_THROW(editor::make_chat_parser()->feed("data: nonsense\n"), editor::LlmError);
}

TEST(ChatStream, KeepsWhatTheServerSaysWentWrong) {
  for (const char* error :
       {R"({"error": {"message": "overloaded", "code": 503}})", R"({"error": "overloaded"})"}) {
    const auto parser = editor::make_chat_parser();
    parser->feed(stream({error}));
    EXPECT_EQ(parser->error(), "overloaded");
  }
}

// --- Claude ---

const std::string kStart =
    R"({"type": "message_start", "message": {"usage": {"input_tokens": 10, )"
    R"("cache_creation_input_tokens": 200, "cache_read_input_tokens": 3000, "output_tokens": 1}}})";

std::string begin(int index, const std::string& block) {
  return R"({"type": "content_block_start", "index": )" + std::to_string(index) +
         R"(, "content_block": {)" + block + "}}";
}
std::string more(int index, const std::string& fields) {
  return R"({"type": "content_block_delta", "index": )" + std::to_string(index) +
         R"(, "delta": {)" + fields + "}}";
}

TEST(ClaudeStream, PutsTheMessageTogether) {
  check(
      editor::make_claude_parser,
      {kStart,
       R"({"type": "ping"})",
       begin(0, R"("type": "thinking", "thinking": "", "signature": "")"),
       more(0, R"("type": "thinking_delta", "thinking": "", "estimated_tokens": 150)"),
       more(0, R"("type": "thinking_delta", "thinking": "", "estimated_tokens": null)"),
       more(0, R"("type": "signature_delta", "signature": "c2ln")"),
       R"({"type": "content_block_stop", "index": 0})",
       begin(1, R"("type": "redacted_thinking", "data": "x")"),
       begin(2, R"("type": "text", "text": "")"),
       more(2, R"("type": "text_delta", "text": "Cutting ")"),
       more(2, R"("type": "text_delta", "text": "it.")"),
       begin(3, R"("type": "tool_use", "id": "t1", "name": "cut", "input": {})"),
       more(3, R"("type": "input_json_delta", "partial_json": "{\"x\": ")"),
       more(3, R"("type": "input_json_delta", "partial_json": "1}")"),
       begin(4, R"("type": "tool_use", "id": "t2", "name": "look", "input": {})"),
       begin(5, R"("type": "tool_use", "id": "t3", "name": "bad", "input": {})"),
       more(5, R"("type": "input_json_delta", "partial_json": "{\"x\": ")"),
       begin(6, R"("type": "text", "text": "")"),
       begin(7, R"("type": "something_new")"),
       more(7, R"("type": "new_delta")"),
       R"({"type": "message_delta", "delta": {"stop_reason": "tool_use"}, "usage": {"output_tokens": 420}})",
       R"({"type": "message_stop"})"},
      [](const LlmResponse& answer) {
        EXPECT_EQ(answer.content, "Cutting it.");
        ASSERT_EQ(answer.tool_calls.size(), 3U);
        EXPECT_EQ(answer.tool_calls[0].id, "t1");
        EXPECT_EQ(answer.tool_calls[0].arguments, R"({"x": 1})");
        EXPECT_EQ(answer.tool_calls[1].arguments, "{}");
        EXPECT_EQ(answer.tool_calls[2].arguments, R"({"x": )");  // the tool runner refuses it
        EXPECT_EQ(answer.usage, (TokenUsage{.sent = 3210, .cached = 3000, .written = 420}));
        ASSERT_TRUE(answer.blocks);
        EXPECT_EQ(to_json(*answer.blocks), json::parse(R"([
            {"type": "thinking", "thinking": "", "signature": "c2ln"},
            {"type": "redacted_thinking", "data": "x"},
            {"type": "text", "text": "Cutting it."},
            {"type": "tool_use", "id": "t1", "name": "cut", "input": {"x": 1}},
            {"type": "tool_use", "id": "t2", "name": "look", "input": {}},
            {"type": "tool_use", "id": "t3", "name": "bad", "input": {}}])"));
      });
}

TEST(ClaudeStream, CountsWhileItThinks) {
  const auto parser = editor::make_claude_parser();
  parser->feed(stream({kStart, begin(0, R"("type": "thinking", "thinking": "")"),
                       more(0, R"("estimated_tokens": 150)"), more(0, R"("estimated_tokens": 50)"),
                       more(0, R"("signature": "long long long")")}));
  EXPECT_EQ(parser->writing(0).thinking_tokens, 200);
  EXPECT_EQ(parser->writing(0).bytes, 0U);
}

TEST(ClaudeStream, AcceptsAnEmptyAnswerAndReportsErrors) {
  check(editor::make_claude_parser, {kStart, R"({"type": "message_stop"})"},
        [](const LlmResponse& answer) {
          EXPECT_FALSE(answer.content);
          EXPECT_FALSE(answer.blocks);
          EXPECT_TRUE(answer.tool_calls.empty());
        });
  const auto parser = editor::make_claude_parser();
  parser->feed(stream({kStart, R"({"type": "error", "error": {"message": "Overloaded"}})"}));
  EXPECT_EQ(parser->error(), "Overloaded");
  EXPECT_FALSE(parser->finished());
}

}  // namespace
