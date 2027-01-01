// The client for Anthropic's own API: what it sends, against a small server on this machine.
#include "model/claude_client.hpp"

#include <gtest/gtest.h>

#include <memory>
#include <nlohmann/json.hpp>
#include <rfl/json.hpp>
#include <string>
#include <vector>

#include "document/generic.hpp"
#include "model/chat_client.hpp"
#include "model_server.hpp"

namespace {

using editor::object;
using nlohmann::json;

const auto kNever = editor::Deadline::max();
const std::string kHello =
    R"(data: {"type": "message_start", "message": {"usage": {"input_tokens": 5}}})"
    "\n\n"
    R"(data: {"type": "content_block_start", "index": 0, "content_block": {"type": "text", "text": ""}})"
    "\n\n"
    R"(data: {"type": "content_block_delta", "index": 0, "delta": {"text": "Hello"}})"
    "\n\n"
    R"(data: {"type": "message_stop"})"
    "\n\n";

TEST(ClaudeClient, TranslatesTheConversation) {
  const rfl::Generic blocks = rfl::json::read<rfl::Generic>(
                                  R"([{"type": "thinking", "thinking": "", "signature": "s"},
                                      {"type": "tool_use", "id": "1", "name": "look", "input": {}}])")
                                  .value();
  const std::vector<editor::Message> messages = {
      editor::text_message("system", "You edit."),
      editor::text_message("user", "Cut it."),
      editor::assistant_message(
          {.content = "Looking.", .tool_calls = {{"1", "look", "{}"}}, .blocks = blocks}),
      editor::tool_message("1", "{\"ok\": true}"),
      editor::parts_message({editor::text_part("Frame 1"), editor::image_part("jpg")}),
      // From before, without blocks.
      editor::assistant_message(
          {.content = "Cutting.", .tool_calls = {{"2", "cut", R"({"x": 1})"}, {"3", "cut", "{"}}}),
      editor::tool_message("2", "a"),
      editor::tool_message("3", "b"),
  };
  const rfl::Generic tool =
      object({{"type", "function"},
              {"function", object({{"name", "cut"},
                                   {"description", "Cuts."},
                                   {"parameters", object({{"type", "object"}})}})}});
  Server server({response(200, kHello)});
  editor::ClaudeClient client(server.endpoint());
  EXPECT_EQ(client.complete(messages, {tool}, kNever, {}).content, "Hello");

  const std::string& request = server.requests.at(0);
  EXPECT_TRUE(request.starts_with("POST /v1/messages ")) << request;
  EXPECT_NE(request.find("Authorization: Bearer secret\r\n"), std::string::npos);
  EXPECT_NE(request.find("anthropic-version: 2026-10-21\r\n"), std::string::npos);
  EXPECT_NE(request.find("anthropic-beta: thinking-token-count-2026-05-13\r\n"), std::string::npos);
  EXPECT_EQ(server.body(0), json::parse(R"({
    "model": "tiny", "max_tokens": 32000, "stream": true, "system": "You edit.",
    "cache_control": {"type": "ephemeral"},
    "tools": [{"name": "cut", "description": "Cuts.", "input_schema": {"type": "object"}}],
    "messages": [
      {"role": "user", "content": [{"type": "text", "text": "Cut it."}]},
      {"role": "assistant", "content": [
        {"type": "thinking", "thinking": "", "signature": "s"},
        {"type": "tool_use", "id": "1", "name": "look", "input": {}}]},
      {"role": "user", "content": [
        {"type": "tool_result", "tool_use_id": "1", "content": "{\"ok\": true}"},
        {"type": "text", "text": "Frame 1"},
        {"type": "image", "source": {"type": "base64", "media_type": "image/jpeg", "data": "anBn"}}]},
      {"role": "assistant", "content": [
        {"type": "text", "text": "Cutting."},
        {"type": "tool_use", "id": "2", "name": "cut", "input": {"x": 1}},
        {"type": "tool_use", "id": "3", "name": "cut", "input": {}}]},
      {"role": "user", "content": [
        {"type": "tool_result", "tool_use_id": "2", "content": "a"},
        {"type": "tool_result", "tool_use_id": "3", "content": "b"}]}]})"));
}

TEST(ClaudeClient, GoesOnWithoutTheCountIfTheBetaEnds) {
  Server server({response(400, "Unexpected value(s) for the `anthropic-beta` header."),
                 response(200, kHello), response(200, kHello)});
  editor::ClaudeClient client(server.endpoint());
  const std::vector<editor::Message> question = {editor::text_message("user", "Hi")};
  EXPECT_EQ(client.complete(question, {}, kNever, {}).content, "Hello");
  EXPECT_EQ(client.complete(question, {}, kNever, {}).content, "Hello");
  ASSERT_EQ(server.requests.size(), 3U);
  EXPECT_NE(server.requests[0].find("anthropic-beta"), std::string::npos);
  EXPECT_EQ(server.requests[1].find("anthropic-beta"), std::string::npos);
  EXPECT_EQ(server.requests[2].find("anthropic-beta"), std::string::npos);
  // Nothing is sent again that a cache could help with.
  EXPECT_FALSE(server.body(1).contains("cache_control"));
}

TEST(ClaudeClient, IsChosenByTheServer) {
  const auto is_claude = [](const char* url) {
    const auto client = editor::make_client({.base_url = url});
    return dynamic_cast<editor::ClaudeClient*>(client.get()) != nullptr;
  };
  EXPECT_TRUE(is_claude("https://api.anthropic.com/v1"));
  EXPECT_FALSE(is_claude("https://api.anthropic.com.example.org/v1"));
  EXPECT_FALSE(is_claude("https://ellm.nrp-nautilus.io/v1"));
  EXPECT_FALSE(is_claude("http://localhost:8080/v1"));
}

}  // namespace
