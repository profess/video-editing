#include "agent/agent_loop.hpp"

#include <algorithm>
#include <cstdio>
#include <iterator>
#include <map>
#include <rfl/json.hpp>
#include <set>
#include <utility>

#include "agent/json_text.hpp"
#include "agent/prompts/system_prompt.hpp"
#include "agent/tools/tools.hpp"
#include "document/document_json.hpp"
#include "document/text.hpp"
#include "operations/registry.hpp"

namespace editor {
namespace {

using Object = rfl::Generic::Object;
using Array = rfl::Generic::Array;
using rfl::Generic;

/// Only the newest batches of frames stay in the conversation.
constexpr std::size_t kKeepImageMessages = 2;
/// Projects with more clips and texts than this are not repeated after every edit.
constexpr std::size_t kMaxRepeatedItems = 30;
constexpr std::size_t kMaxListedChanges = 30;
constexpr std::size_t kMaxListedIssues = 20;
/// A review doesn't begin with less time than this left.
constexpr std::chrono::seconds kReviewTime{30};
/// How much a review may change the project's length, beyond the length of what it was shown.
constexpr Ms kReviewSlack = 2'000;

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

/// The clips and texts of a `get_project` answer, by id, in timeline order.
std::vector<std::pair<std::string, Object>> items_of_view(const Object& project) {
  std::vector<std::pair<std::string, Object>> items;
  for (const auto& [list, id] : {std::pair("clips", "clip_id"), std::pair("texts", "text_id")}) {
    const Array entries = project.at(list).to_array().value();
    for (const Generic& entry : entries) {
      const Object item = entry.to_object().value();
      items.emplace_back(item.at(id).to_string().value(), item);
    }
  }
  std::ranges::stable_sort(items, {}, [](const auto& item) {
    return item.second.at("timeline_start_ms").to_int64().value();
  });
  return items;
}

/// What an edit changed, for projects that are too large to repeat.
Generic changes_view(const Object& before, const Object& after) {
  const auto old_items = items_of_view(before);
  const auto new_items = items_of_view(after);
  std::map<std::string, std::string> old_text;
  for (const auto& [id, item] : old_items) old_text[id] = json_text(Generic(item));
  Array changed;
  std::set<std::string> present;
  std::size_t changed_count = 0;
  for (const auto& [id, item] : new_items) {
    present.insert(id);
    const auto old = old_text.find(id);
    if (old != old_text.end() && old->second == json_text(Generic(item))) continue;
    if (++changed_count <= kMaxListedChanges) changed.emplace_back(item);
  }
  Array removed;
  std::size_t removed_count = 0;
  for (const auto& [id, item] : old_items) {
    if (present.contains(id)) continue;
    if (++removed_count <= kMaxListedChanges) removed.emplace_back(id);
  }
  Object view;
  view["duration_ms"] = after.at("duration_ms");
  view["tracks"] = after.at("tracks");
  view["changed"] = Generic(changed);
  view["more_changed"] = Generic(static_cast<std::int64_t>(changed_count - changed.size()));
  view["removed_ids"] = Generic(removed);
  view["more_removed"] = Generic(static_cast<std::int64_t>(removed_count - removed.size()));
  return Generic(view);
}

std::size_t item_count(const ProjectDocument& document) {
  std::size_t count = 0;
  for (const Track& track : document.tracks) {
    if (const auto* clips = clips_of(track)) count += clips->size();
    if (const auto* items = editor::items_of(track)) count += items->size();
  }
  return count;
}

/// What the model is told after an edit with likely mistakes.
std::string review_request(const std::vector<EditIssue>& issues) {
  std::string text = "Automatic check of your edit. It found:\n";
  for (std::size_t i = 0; i < std::min(issues.size(), kMaxListedIssues); ++i) {
    text += "- " + issues[i].message + "\n";
  }
  return text +
         "Fix what is a mistake. Leave what the user asked for. Then reply again with the complete "
         "summary of everything you changed, and say why you left anything.";
}

/// Whether the result of a review is worse than what it began with.
bool is_worse(const AgentResult& reviewed, const AgentResult& before,
              const ProjectDocument& original) {
  if (reviewed.issues.size() > before.issues.size()) return true;
  if (write_document(reviewed.document) == write_document(original)) return true;
  Ms allowed = kReviewSlack;
  for (const EditIssue& issue : before.issues) allowed += issue.end_ms - issue.start_ms;
  return std::abs(duration_ms(reviewed.document) - duration_ms(before.document)) > allowed;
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
    GroupResult edited = apply_one(result.document, {operation.name, arguments}, context);
    const ProjectDocument before = std::exchange(result.document, std::move(edited.document));
    const std::vector<std::string>& created = edited.operations.front().created_ids;
    Object done;
    done["ok"] = Generic(true);
    done["created_ids"] = Generic(Generic::Array(created.begin(), created.end()));
    const auto view = [&](const ProjectDocument& document) {
      return run_read_tool(document, "get_project", Generic(Object()), context);
    };
    if (item_count(result.document) <= kMaxRepeatedItems) {
      done["project"] = view(result.document);
    } else {
      done["changes"] =
          changes_view(view(before).to_object().value(), view(result.document).to_object().value());
    }
    result.operations.push_back(std::move(edited.operations.front()));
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
  perception.assets = context.assets;
  const std::vector<Generic> tools = tool_definitions(perception.frames != nullptr);
  std::vector<Message> messages = {
      text_message("system",
                   system_prompt(document, context, perception, options.mode, options.brief)),
      text_message("user", prompt)};
  std::vector<std::size_t> image_messages;  // where frames are in `messages`
  std::optional<std::string> last_message;
  Session session{std::move(context), perception, {.document = document}, {}, {}};

  const Ms one_frame = min_duration_ms(document);
  const std::vector<EditIssue> issues_before =
      find_issues(document, perception.footage, session.context.assets);
  const auto find_new_issues = [&] {
    return new_issues(
        issues_before,
        find_issues(session.result.document, perception.footage, session.context.assets),
        one_frame);
  };
  const auto fail = [&](AgentFailed::Code code, const std::string& message) {
    session.result.issues = find_new_issues();
    return AgentFailed(code, message, session.result, last_message);
  };
  const auto check = [&] {
    if (is_stopped(options.stop)) throw fail(AgentFailed::Code::stopped, "stopped");
    if (std::chrono::steady_clock::now() < deadline) return;
    const double seconds = std::chrono::duration<double>(options.timeout).count();
    char text[64];
    std::snprintf(text, sizeof text, "the agent did not finish within %g s", seconds);
    throw fail(AgentFailed::Code::timeout, text);
  };

  // Until the model replies without calling tools. Throws AgentFailed.
  const auto run = [&] {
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
        check();  // running out of time and stopping also end the call
        throw fail(AgentFailed::Code::llm_error, error.what());
      }
      check();
      last_message = response.content;
      if (response.tool_calls.empty()) {
        session.result.reply = strip(response.content.value_or(""));
        if (session.result.reply.empty()) session.result.reply = "Done.";
        session.result.issues = find_new_issues();
        return;
      }
      messages.push_back(assistant_message(response));
      for (const ToolCall& call : response.tool_calls) {
        messages.push_back(tool_message(call.id, json_text(session.execute(call))));
        check();
      }
      if (!session.images.empty()) {
        image_messages.push_back(messages.size());
        messages.push_back(session.take_images());
      }
    }
    throw fail(AgentFailed::Code::step_limit, "the agent did not finish within " +
                                                  std::to_string(options.max_llm_calls) +
                                                  " model calls");
  };

  run();
  AgentResult& result = session.result;
  if (!options.review || result.operations.empty() || result.issues.empty() ||
      result.llm_calls >= options.max_llm_calls ||
      std::chrono::steady_clock::now() + kReviewTime > deadline) {
    return std::move(result);
  }
  AgentResult before = result;
  messages.push_back(text_message("assistant", result.reply));
  messages.push_back(text_message("user", review_request(result.issues)));
  bool keep_before = false;
  try {
    run();
    keep_before = is_worse(result, before, document);
  } catch (const AgentFailed& failed) {
    if (failed.code == AgentFailed::Code::stopped) throw;
    keep_before = true;
  }
  if (keep_before) {
    before.llm_calls = result.llm_calls;
    before.looked_at = std::move(result.looked_at);
    result = std::move(before);
  }
  result.reviewed = true;
  return std::move(result);
}

}  // namespace editor
