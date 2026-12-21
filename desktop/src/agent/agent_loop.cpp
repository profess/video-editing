#include "agent/agent_loop.hpp"

#include <algorithm>
#include <cstdio>
#include <iterator>
#include <rfl/json.hpp>
#include <utility>

#include "agent/json_text.hpp"
#include "agent/system_prompt.hpp"
#include "agent/tools.hpp"
#include "document/text.hpp"
#include "operations/params.hpp"
#include "operations/registry.hpp"

namespace editor {
namespace {

using Object = rfl::Generic::Object;
using rfl::Generic;

/// Only the newest batches of frames stay in the conversation.
constexpr std::size_t kKeepImageMessages = 2;

Generic success(const char* key, Generic value) {
  Object result;
  result["ok"] = Generic(true);
  result[key] = std::move(value);
  return Generic(result);
}

Generic failure(const OperationError& error) {
  Object details;
  details["op"] = Generic(error.op);
  details["rule"] = Generic(error.rule);
  details["field"] = error.field ? Generic(*error.field) : Generic();
  details["message"] = Generic(std::string(error.what()));
  Object result;
  result["ok"] = Generic(false);
  result["error"] = Generic(details);
  return Generic(result);
}

template <class Spec>
const Spec* find_by_name(const std::vector<Spec>& specs, const std::string& name) {
  const auto found = std::ranges::find(specs, name, &Spec::name);
  return found == specs.end() ? nullptr : &*found;
}

Generic parse_arguments(const ToolCall& call) {
  const auto arguments = rfl::json::read<Generic>(call.arguments.empty() ? "{}" : call.arguments);
  if (!arguments) {
    throw OperationError(call.name, "invalid_arguments", "arguments are not valid JSON");
  }
  if (!arguments->to_object()) {
    throw OperationError(call.name, "invalid_arguments", "arguments must be a JSON object");
  }
  return *arguments;
}

/// One run: the working document, and what has been done to it so far.
struct Session {
  EditContext context;
  PerceptionContext& perception;
  AgentResult result;
  /// Frames asked for in this turn, and the calls that asked.
  std::vector<FrameImage> images;
  std::string image_calls;

  /// Runs one tool call and returns its result for the model.
  Generic execute(const ToolCall& call) {
    try {
      return dispatch(call);
    } catch (const OperationError& error) {
      return failure(error);
    }
  }

  Generic dispatch(const ToolCall& call) {
    const OperationSpec* operation = find_by_name(operations(), call.name);
    const PerceptionTool* tool = find_by_name(perception_tools(), call.name);
    if (tool && tool->needs_vision && !perception.frames) tool = nullptr;
    if (!operation && !tool) {
      throw OperationError(call.name, "unknown_tool", "no tool named '" + call.name + "'");
    }
    const Generic arguments = parse_arguments(call);
    if (tool) return look(*tool, call.id, arguments);
    if (operation->read) {
      return success("data", run_read_tool(result.document, call.name, arguments, context));
    }
    return edit(*operation, arguments);
  }

  Generic look(const PerceptionTool& tool, const std::string& call_id, const Generic& arguments) {
    Object looked;
    looked["tool"] = Generic(tool.name);
    looked["args"] = arguments;
    result.looked_at.emplace_back(looked);
    PerceptionResult seen = tool.run(result.document, arguments, perception);
    if (!seen.images.empty()) image_calls += (image_calls.empty() ? "" : ", ") + call_id;
    std::ranges::move(seen.images, std::back_inserter(images));
    return success("data", std::move(seen.data));
  }

  Generic edit(const OperationSpec& operation, const Generic& arguments) {
    OperationResult edited = apply_operation(result.document, operation.name, arguments, context);
    result.document = std::move(edited.document);
    result.operations.push_back({operation.name,
                                 check_params(operation.name, operation.params_schema, arguments),
                                 edited.created_ids});
    Object done;
    done["ok"] = Generic(true);
    done["created_ids"] =
        Generic(Generic::Array(edited.created_ids.begin(), edited.created_ids.end()));
    done["project"] = run_read_tool(result.document, "get_project", Generic(Object()), context);
    return Generic(done);
  }

  /// This turn's frames, each with its label. Tool messages can't carry images, so they follow
  /// the tool results as a user message.
  Message take_images() {
    std::vector<Generic> parts = {
        text_part("Frames requested by view_frames (call " + image_calls + "):")};
    for (const FrameImage& image : images) {
      parts.push_back(text_part(image.label));
      parts.push_back(image_part(image.jpeg));
    }
    images.clear();
    image_calls.clear();
    return parts_message(std::move(parts));
  }
};

}  // namespace

AgentResult run_agent(const std::string& prompt, const ProjectDocument& document,
                      EditContext context, LlmClient& llm, PerceptionContext& perception,
                      const AgentOptions& options) {
  const Deadline deadline = std::chrono::steady_clock::now() + options.timeout;
  context.actor = Actor::agent;
  const std::vector<Generic> tools = tool_definitions(perception.frames != nullptr);
  std::vector<Message> messages = {
      text_message("system", system_prompt(document, context, perception, options.mode)),
      text_message("user", prompt)};
  std::vector<std::size_t> image_messages;  // where frames are in `messages`
  std::optional<std::string> last_message;
  Session session{std::move(context), perception, {.document = document}, {}, {}};

  const auto fail = [&](AgentFailed::Code code, const std::string& message) {
    return AgentFailed(code, message, session.result, last_message);
  };
  const auto check_time = [&] {
    if (std::chrono::steady_clock::now() < deadline) return;
    const double seconds = std::chrono::duration<double>(options.timeout).count();
    char text[64];
    std::snprintf(text, sizeof text, "the agent did not finish within %g s", seconds);
    throw fail(AgentFailed::Code::timeout, text);
  };

  while (session.result.llm_calls < options.max_llm_calls) {
    ++session.result.llm_calls;
    if (image_messages.size() > kKeepImageMessages) {
      messages[image_messages.front()] =
          text_message("user", "[frames from an earlier view_frames call omitted]");
      image_messages.erase(image_messages.begin());
    }
    LlmResponse response;
    try {
      response = llm.complete(messages, tools, deadline);
    } catch (const LlmError& error) {
      check_time();  // running out of time also ends the call
      throw fail(AgentFailed::Code::llm_error, error.what());
    }
    check_time();
    last_message = response.content;
    if (response.tool_calls.empty()) {
      session.result.reply = strip(response.content.value_or(""));
      if (session.result.reply.empty()) session.result.reply = "Done.";
      return std::move(session.result);
    }
    messages.push_back(assistant_message(response));
    for (const ToolCall& call : response.tool_calls) {
      messages.push_back(tool_message(call.id, json_text(session.execute(call))));
      check_time();
    }
    if (!session.images.empty()) {
      image_messages.push_back(messages.size());
      messages.push_back(session.take_images());
    }
  }
  throw fail(
      AgentFailed::Code::step_limit,
      "the agent did not finish within " + std::to_string(options.max_llm_calls) + " model calls");
}

}  // namespace editor
