// The HTTP model client against a small server on this machine.
#include "model/chat_client.hpp"

#include <arpa/inet.h>
#include <gtest/gtest.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <chrono>
#include <nlohmann/json.hpp>
#include <string>
#include <thread>
#include <vector>

namespace {

using namespace std::chrono_literals;
using nlohmann::json;

constexpr const char* kHello = R"({"choices": [{"message": {"content": "Hello"}}]})";

std::string response(int status, const std::string& body) {
  return "HTTP/1.1 " + std::to_string(status) +
         " X\r\nConnection: close\r\nContent-Length: " + std::to_string(body.size()) + "\r\n\r\n" +
         body;
}

/// Answers one connection after the other with the given responses; an empty one is never sent.
class Server {
 public:
  explicit Server(std::vector<std::string> responses) {
    listener_ = socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    socklen_t size = sizeof address;
    if (bind(listener_, reinterpret_cast<sockaddr*>(&address), size) != 0 ||
        listen(listener_, 8) != 0 ||
        getsockname(listener_, reinterpret_cast<sockaddr*>(&address), &size) != 0) {
      throw std::runtime_error("cannot start the test server");
    }
    port_ = ntohs(address.sin_port);
    thread_ = std::thread([this, responses = std::move(responses)] {
      for (const std::string& text : responses) serve(text);
    });
  }
  ~Server() {
    shutdown(listener_, SHUT_RDWR);
    close(listener_);
    thread_.join();
  }
  Server(const Server&) = delete;
  Server& operator=(const Server&) = delete;

  editor::ChatEndpoint endpoint() const {
    return {.base_url = "http://127.0.0.1:" + std::to_string(port_) + "/v1",
            .token = "secret",
            .model = "tiny",
            .retry_delay = 1ms};
  }

  /// Requests as received, headers included. Read only after the client is done.
  std::vector<std::string> requests;

 private:
  void serve(const std::string& text) {
    const int client = accept(listener_, nullptr, nullptr);
    if (client < 0) return;
    std::string request;
    char buffer[4096];
    while (!is_complete(request)) {
      const ssize_t count = read(client, buffer, sizeof buffer);
      if (count <= 0) break;
      request.append(buffer, static_cast<std::size_t>(count));
    }
    requests.push_back(request);
    if (text.empty()) {
      while (read(client, buffer, sizeof buffer) > 0) continue;  // until the client gives up
    } else {
      write(client, text.data(), text.size());
    }
    close(client);
  }

  static bool is_complete(const std::string& request) {
    const auto body = request.find("\r\n\r\n");
    const auto length = request.find("Content-Length: ");
    return body != std::string::npos && length != std::string::npos &&
           request.size() >= body + 4 + std::stoul(request.substr(length + 16));
  }

  int listener_ = -1;
  int port_ = 0;
  std::thread thread_;
};

const std::vector<editor::Message> kMessages = {editor::text_message("user", "Hi “you”")};
const auto kNever = editor::Deadline::max();

std::string error_of(editor::ChatClient& client, editor::Deadline deadline = kNever) {
  try {
    client.complete(kMessages, {}, deadline);
  } catch (const editor::LlmError& error) {
    return error.what();
  }
  return "no error";
}

TEST(ChatClient, SendsTheConversationAndReadsTheReply) {
  Server server({response(200, kHello)});
  editor::ChatClient client(server.endpoint());
  const auto reply = client.complete(kMessages, {}, kNever);
  EXPECT_EQ(reply.content, "Hello");
  EXPECT_TRUE(reply.tool_calls.empty());

  const std::string& request = server.requests.at(0);
  EXPECT_TRUE(request.starts_with("POST /v1/chat/completions ")) << request;
  EXPECT_NE(request.find("Authorization: Bearer secret\r\n"), std::string::npos);
  const json body = json::parse(request.substr(request.find("\r\n\r\n") + 4));
  EXPECT_EQ(body, (json{{"model", "tiny"},
                        {"temperature", 0},
                        {"messages", {{{"role", "user"}, {"content", "Hi “you”"}}}}}));
}

TEST(ChatClient, SendsToolsAndReadsToolCalls) {
  Server server({response(200, R"({"choices": [{"message": {"content": null, "tool_calls": [
      {"id": "1", "type": "function", "function": {"name": "cut", "arguments": "{\"a\": 1}"}},
      {"id": "2", "type": "function", "function": {"name": "look"}}]}}]})")});
  editor::ChatClient client(server.endpoint());
  rfl::Generic::Object tool;
  tool["type"] = rfl::Generic("function");
  const auto reply = client.complete(kMessages, {rfl::Generic(tool)}, kNever);
  EXPECT_FALSE(reply.content);
  ASSERT_EQ(reply.tool_calls.size(), 2u);
  EXPECT_EQ(reply.tool_calls[0].name, "cut");
  EXPECT_EQ(reply.tool_calls[0].arguments, R"({"a": 1})");
  EXPECT_EQ(reply.tool_calls[1].arguments, "{}");
  const std::string& request = server.requests.at(0);
  const json body = json::parse(request.substr(request.find("\r\n\r\n") + 4));
  EXPECT_EQ(body.at("tool_choice"), "auto");
  EXPECT_EQ(body.at("tools"), (json{{{"type", "function"}}}));
}

TEST(ChatClient, RetriesABusyOrFailingServer) {
  Server server({response(429, "slow down"), response(503, "later"), response(200, kHello)});
  editor::ChatClient client(server.endpoint());
  EXPECT_EQ(client.complete(kMessages, {}, kNever).content, "Hello");
  EXPECT_EQ(server.requests.size(), 3u);
}

TEST(ChatClient, LeavesTheTemperatureOutIfTheModelRefusesIt) {
  Server server({response(400, "`temperature` is deprecated for this model."),
                 response(200, kHello), response(200, kHello)});
  editor::ChatClient client(server.endpoint());
  EXPECT_EQ(client.complete(kMessages, {}, kNever).content, "Hello");
  EXPECT_EQ(client.complete(kMessages, {}, kNever).content, "Hello");
  ASSERT_EQ(server.requests.size(), 3u);
  EXPECT_NE(server.requests[0].find("temperature"), std::string::npos);
  EXPECT_EQ(server.requests[1].find("temperature"), std::string::npos);
  EXPECT_EQ(server.requests[2].find("temperature"), std::string::npos);  // it remembers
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
  Server server({response(200, "<html>"), response(200, R"({"choices": []})")});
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
