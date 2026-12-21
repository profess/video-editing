#include "agent/llm.hpp"

#include <cstdint>
#include <utility>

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

Message text_message(const std::string& role, const std::string& text) {
  Object message;
  message["role"] = Generic(role);
  message["content"] = Generic(text);
  return Generic(message);
}

Generic text_part(const std::string& text) {
  Object part;
  part["type"] = Generic("text");
  part["text"] = Generic(text);
  return Generic(part);
}

Generic image_part(const std::string& jpeg) {
  Object url;
  url["url"] = Generic("data:image/jpeg;base64," + base64(jpeg));
  Object part;
  part["type"] = Generic("image_url");
  part["image_url"] = Generic(url);
  return Generic(part);
}

Message parts_message(std::vector<Generic> parts) {
  Object message;
  message["role"] = Generic("user");
  message["content"] = Generic(std::move(parts));
  return Generic(message);
}

Message assistant_message(const LlmResponse& response) {
  Object message;
  message["role"] = Generic("assistant");
  message["content"] = Generic(response.content.value_or(""));
  Generic::Array calls;
  for (const ToolCall& call : response.tool_calls) {
    Object function;
    function["name"] = Generic(call.name);
    function["arguments"] = Generic(call.arguments);
    Object item;
    item["id"] = Generic(call.id);
    item["type"] = Generic("function");
    item["function"] = Generic(function);
    calls.push_back(Generic(item));
  }
  if (!calls.empty()) message["tool_calls"] = Generic(calls);
  return Generic(message);
}

Message tool_message(const std::string& call_id, const std::string& result) {
  Object message;
  message["role"] = Generic("tool");
  message["tool_call_id"] = Generic(call_id);
  message["content"] = Generic(result);
  return Generic(message);
}

}  // namespace editor
