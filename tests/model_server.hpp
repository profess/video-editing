// A model server on this machine that answers with what a test gives it.
#pragma once

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <nlohmann/json.hpp>
#include <semaphore>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include "model/streaming_client.hpp"

inline std::string response(int status, const std::string& body) {
  return "HTTP/1.1 " + std::to_string(status) + " X\r\nConnection: close\r\n\r\n" + body;
}

/// In a response: what follows is sent only after `Server::go_on`.
inline constexpr char kPause = '\x01';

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
    may_go_on_.release(100);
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
            .retry_delay = std::chrono::milliseconds(1)};
  }

  void go_on() { may_go_on_.release(); }

  /// Requests as received, headers included. Read only after the client is done.
  std::vector<std::string> requests;

  nlohmann::json body(std::size_t i) const {
    const std::string& request = requests.at(i);
    return nlohmann::json::parse(request.substr(request.find("\r\n\r\n") + 4));
  }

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
      for (std::size_t begin = 0; begin <= text.size();) {
        const std::size_t end = std::min(text.find(kPause, begin), text.size());
        write(client, text.data() + begin, end - begin);
        if (end < text.size()) may_go_on_.acquire();
        begin = end + 1;
      }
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
  std::counting_semaphore<> may_go_on_{0};
  std::thread thread_;
};
