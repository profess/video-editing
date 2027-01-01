// The client for OpenAI-compatible servers against a small server on this machine.
#include "model/chat_client.hpp"

#include <gtest/gtest.h>

#include <chrono>
#include <nlohmann/json.hpp>
#include <string>
#include <thread>
#include <vector>

#include "model_server.hpp"

namespace {

using namespace std::chrono_literals;
using nlohmann::json;

std::string chunk(const std::string& data) { return "data: " + data + "\n\n"; }

const std::string kHello = chunk(R"({"choices": [{"delta": {"content": "Hel"}}]})") +
                           chunk(R"({"choices": [{"delta": {"content": "lo"}}]})") +
                           chunk(R"({"choices": [{"delta": {}, "finish_reason": "stop"}]})") +
                           chunk("[DONE]");

const std::vector<editor::Message> kMessages = {editor::text_message("user", "Hi “you”")};
const auto kNever = editor::Deadline::max();

std::string error_of(editor::ChatClient& client, editor::Deadline deadline = kNever) {
  try {
    client.complete(kMessages, {}, deadline, {});
  } catch (const editor::LlmError& error) {
    return error.what();
  }
  return "no error";
}

TEST(ChatClient, SendsTheConversationAndReadsTheReply) {
  Server server({response(200, kHello)});
  editor::ChatClient client(server.endpoint());
  const auto reply = client.complete(kMessages, {}, kNever, {});
  EXPECT_EQ(reply.content, "Hello");
  EXPECT_TRUE(reply.tool_calls.empty());

  const std::string& request = server.requests.at(0);
  EXPECT_TRUE(request.starts_with("POST /v1/chat/completions ")) << request;
  EXPECT_NE(request.find("Authorization: Bearer secret\r\n"), std::string::npos);
  EXPECT_EQ(server.body(0), (json{{"model", "tiny"},
                                  {"temperature", 0},
                                  {"stream", true},
                                  {"stream_options", {{"include_usage", true}}},
                                  {"messages", {{{"role", "user"}, {"content", "Hi “you”"}}}}}));
}

TEST(ChatClient, SendsToolsAndReportsWhatArrives) {
  const std::string name = chunk(R"({"choices": [{"delta": {"tool_calls": [
          {"index": 0, "id": "1", "function": {"name": "cut"}}]}}]})");
  const std::string arguments = chunk(R"({"choices": [{"delta": {"tool_calls": [
          {"index": 0, "function": {"arguments": "{\"a\": 1}"}}]}}]})") +
                                chunk("[DONE]");
  // A chunk has no line breaks.
  const auto flat = [](std::string text) { return text.replace(text.find('\n'), 1, " "); };
  Server server({response(200, flat(name) + kPause + flat(arguments))});
  editor::ChatClient client(server.endpoint());
  rfl::Generic::Object tool;
  tool["type"] = rfl::Generic("function");
  std::vector<std::string> seen;
  const auto reply =
      client.complete(kMessages, {rfl::Generic(tool)}, std::chrono::steady_clock::now() + 10s,
                      [&](const editor::Writing& writing) {
                        const editor::ToolCall& call = writing.so_far.tool_calls.at(0);
                        seen.push_back(call.name + call.arguments);
                        server.go_on();
                      });
  EXPECT_EQ(seen, (std::vector<std::string>{"cut", R"(cut{"a": 1})"}));
  EXPECT_EQ(reply.tool_calls.at(0).arguments, R"({"a": 1})");
  EXPECT_EQ(server.body(0).at("tool_choice"), "auto");
  EXPECT_EQ(server.body(0).at("tools"), (json{{{"type", "function"}}}));
}

TEST(ChatClient, AsksAgainIfTheAnswerBreaksOff) {
  const std::string half = chunk(R"({"choices": [{"delta": {"content": "Hal"}}]})");
  const std::string promised = "HTTP/1.1 200 X\r\nContent-Length: 500\r\n\r\n";
  for (const std::string& broken :
       {response(200, half), response(200, half + "data: {\"cho"),
        response(200, half + chunk(R"({"error": {"message": "overloaded"}})")),
        promised + ": wait\n", promised + "da"}) {
    Server server({broken, response(200, kHello)});
    editor::ChatClient client(server.endpoint());
    int attempt = -1;
    const auto reply = client.complete(
        kMessages, {}, kNever, [&](const editor::Writing& writing) { attempt = writing.attempt; });
    EXPECT_EQ(reply.content, "Hello") << broken;
    EXPECT_EQ(attempt, 1);
  }
  const std::string error = response(200, chunk(R"({"error": {"message": "overloaded"}})"));
  Server server(
      {error, error, error, response(200, half), response(200, half), response(200, half)});
  editor::ChatClient client(server.endpoint());
  EXPECT_EQ(error_of(client), "the model server answered with an error: overloaded");
  EXPECT_EQ(error_of(client), "the model's answer broke off");
}

TEST(ChatClient, KeepsAnAnswerThatWasCompleteWhenTheConnectionBroke) {
  Server server({"HTTP/1.1 200 X\r\nContent-Length: 5000\r\n\r\n" + kHello});
  editor::ChatClient client(server.endpoint());
  EXPECT_EQ(client.complete(kMessages, {}, kNever, {}).content, "Hello");
}

TEST(ChatClient, PassesOnWhatTheListenerThrows) {
  Server server({response(200, kHello), response(200, kHello)});
  editor::ChatClient client(server.endpoint());
  EXPECT_THROW(client.complete(kMessages, {}, kNever,
                               [](const editor::Writing&) { throw std::logic_error("no"); }),
               std::logic_error);
  EXPECT_EQ(server.requests.size(), 1u);
}

TEST(ChatClient, RetriesABusyOrFailingServer) {
  Server server({response(429, "slow down"), response(503, "later"), response(200, kHello)});
  editor::ChatClient client(server.endpoint());
  EXPECT_EQ(client.complete(kMessages, {}, kNever, {}).content, "Hello");
  EXPECT_EQ(server.requests.size(), 3u);
}

TEST(ChatClient, LeavesTheTemperatureOutIfTheModelRefusesIt) {
  Server server({response(400, "`temperature` is deprecated for this model."),
                 response(200, kHello), response(200, kHello)});
  editor::ChatClient client(server.endpoint());
  EXPECT_EQ(client.complete(kMessages, {}, kNever, {}).content, "Hello");
  EXPECT_EQ(client.complete(kMessages, {}, kNever, {}).content, "Hello");
  ASSERT_EQ(server.requests.size(), 3u);
  EXPECT_NE(server.requests[0].find("temperature"), std::string::npos);
  EXPECT_EQ(server.requests[1].find("temperature"), std::string::npos);
  EXPECT_EQ(server.requests[2].find("temperature"), std::string::npos);  // it remembers
}

TEST(ChatClient, DoesWithoutUsageIfTheServerRefusesToSendIt) {
  Server server({response(422, "extra field: stream_options"), response(200, kHello)});
  editor::ChatClient client(server.endpoint());
  EXPECT_EQ(client.complete(kMessages, {}, kNever, {}).content, "Hello");
  EXPECT_FALSE(server.body(1).contains("stream_options"));
  EXPECT_TRUE(server.body(1).contains("temperature"));
}

TEST(ChatClient, GivesUpAfterTwoRetries) {
  Server server({response(500, "a"), response(500, "b"), response(500, "c")});
  editor::ChatClient client(server.endpoint());
  EXPECT_EQ(error_of(client), "the model server answered HTTP 500: c");
}

TEST(ChatClient, DoesNotRetryARejectedRequest) {
  Server server({response(401, "bad token"), response(200, kHello)});
  editor::ChatClient client(server.endpoint());
  EXPECT_EQ(error_of(client), "the model server answered HTTP 401: bad token");
  EXPECT_EQ(server.requests.size(), 1u);
}

TEST(ChatClient, RejectsAnswersThatAreNotAReply) {
  Server server(
      {response(200, "<html>"), response(200, chunk(R"({"choices": []})") + chunk("[DONE]"))});
  editor::ChatClient client(server.endpoint());
  EXPECT_EQ(error_of(client), "the model server's answer is not a chat completion");
  EXPECT_EQ(error_of(client), "model returned no choices");
}

TEST(ChatClient, StopsAtTheDeadline) {
  Server server({""});
  editor::ChatClient client(server.endpoint());
  const auto started = std::chrono::steady_clock::now();
  EXPECT_NE(error_of(client, started + 1s), "no error");
  EXPECT_LT(std::chrono::steady_clock::now() - started, 3s);
  EXPECT_EQ(server.requests.size(), 1U);  // a slow answer isn't asked for again
}

TEST(ChatClient, ReportsAnUnreachableServer) {
  editor::ChatEndpoint endpoint;
  {
    Server gone({});
    endpoint = gone.endpoint();
  }
  editor::ChatClient client(endpoint);
  EXPECT_TRUE(error_of(client).starts_with("could not reach the model")) << error_of(client);
}

TEST(ChatClient, CanBeStoppedWhileItWaits) {
  Server server({""});
  editor::StopFlag stop = false;
  editor::ChatClient client(server.endpoint(), &stop);
  std::thread stopper([&] {
    std::this_thread::sleep_for(50ms);
    stop = true;
  });
  const auto started = std::chrono::steady_clock::now();
  EXPECT_NE(error_of(client), "no error");
  EXPECT_LT(std::chrono::steady_clock::now() - started, 3s);
  stopper.join();
}

}  // namespace
