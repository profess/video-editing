#include "model/llm.hpp"

#include <cstdint>
#include <utility>

#include "document/generic.hpp"

namespace editor {
namespace {

using Object = rfl::Generic::Object;
using rfl::Generic;

std::string base64(const std::string& bytes) {
  constexpr const char* digits = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  std::string out;
  out.reserve((bytes.size() + 2) / 3 * 4);
  for (std::size_t i = 0; i < bytes.size(); i += 3) {
    std::uint32_t group = 0;
    for (std::size_t k = 0; k < 3; ++k) {
      group = group << 8 | (i + k < bytes.size() ? static_cast<unsigned char>(bytes[i + k]) : 0u);
    }
    for (std::size_t k = 0; k < 4; ++k) {
      out += i + k <= bytes.size() ? digits[(group >> (18 - 6 * k)) & 0x3F] : '=';
    }
  }
  return out;
}

}  // namespace

TokenUsage& TokenUsage::operator+=(const TokenUsage& other) {
  sent += other.sent;
  cached += other.cached;
  written += other.written;
  estimated = estimated || other.estimated;
  return *this;
}

Message text_message(const std::string& role, const std::string& text) {
  return object({{"role", role}, {"content", text}});
}

Generic text_part(const std::string& text) { return object({{"type", "text"}, {"text", text}}); }

Generic image_part(const std::string& jpeg) {
  return object({{"type", "image_url"},
                 {"image_url", object({{"url", "data:image/jpeg;base64," + base64(jpeg)}})}});
}

Message parts_message(std::vector<Generic> parts) {
  return object({{"role", "user"}, {"content", std::move(parts)}});
}

Message assistant_message(const LlmResponse& response) {
  Object message;
  message["role"] = Generic("assistant");
  message["content"] = Generic(response.content.value_or(""));
  Generic::Array calls;
  for (const ToolCall& call : response.tool_calls) {
    calls.push_back(
        object({{"id", call.id},
                {"type", "function"},
                {"function", object({{"name", call.name}, {"arguments", call.arguments}})}}));
  }
  if (!calls.empty()) message["tool_calls"] = Generic(calls);
  if (response.blocks) message["blocks"] = *response.blocks;
  return Generic(message);
}

Message tool_message(const std::string& call_id, const std::string& result) {
  return object({{"role", "tool"}, {"tool_call_id", call_id}, {"content", result}});
}

}  // namespace editor
