#include "agent/tool_runner.hpp"

#include <algorithm>
#include <iterator>
#include <map>
#include <rfl/json.hpp>
#include <set>
#include <utility>

#include "agent/json_text.hpp"
#include "document/generic.hpp"
#include "operations/registry.hpp"

namespace editor {
namespace {

using Object = rfl::Generic::Object;
using Array = rfl::Generic::Array;
using rfl::Generic;

/// Projects with more clips and texts than this are not repeated after every edit.
constexpr std::size_t kMaxRepeatedItems = 30;
constexpr std::size_t kMaxListedChanges = 30;

Generic success(const char* key, Generic value) {
  return object({{"ok", true}, {key, std::move(value)}});
}

Generic failure(const OperationError& error) {
  return object({{"ok", false},
                 {"error", object({{"op", error.op},
                                   {"rule", error.rule},
                                   {"field", error.field ? Generic(*error.field) : Generic()},
                                   {"message", std::string(error.what())}})}});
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
  return object({{"duration_ms", after.at("duration_ms")},
                 {"tracks", after.at("tracks")},
                 {"changed", changed},
                 {"more_changed", static_cast<std::int64_t>(changed_count - changed.size())},
                 {"removed_ids", removed},
                 {"more_removed", static_cast<std::int64_t>(removed_count - removed.size())}});
}

std::size_t item_count(const ProjectDocument& document) {
  std::size_t count = 0;
  for (const Track& track : document.tracks) {
    if (const auto* clips = clips_of(track)) count += clips->size();
    if (const auto* items = editor::items_of(track)) count += items->size();
  }
  return count;
}

}  // namespace

ToolRunner::ToolRunner(const ProjectDocument& document, EditContext context,
                       PerceptionContext& perception)
    : result{.document = document}, context_(std::move(context)), perception_(perception) {}

rfl::Generic ToolRunner::run(const ToolCall& call) {
  try {
    return dispatch(call);
  } catch (const OperationError& error) {
    return failure(error);
  }
}

rfl::Generic ToolRunner::dispatch(const ToolCall& call) {
  const OperationSpec* operation = find_by_name(operations(), call.name);
  const PerceptionTool* tool = find_by_name(perception_tools(), call.name);
  if (tool && tool->needs_vision && !perception_.frames) tool = nullptr;
  if (!operation && !tool) {
    throw OperationError(call.name, "unknown_tool", "no tool named '" + call.name + "'");
  }
  const Generic arguments = parse_arguments(call);
  if (tool) return look(*tool, call.id, arguments);
  if (operation->read) {
    return success("data", run_read_tool(result.document, call.name, arguments, context_));
  }
  return edit(*operation, arguments);
}

rfl::Generic ToolRunner::look(const PerceptionTool& tool, const std::string& call_id,
                              const Generic& arguments) {
  result.looked_at.push_back(object({{"tool", tool.name}, {"args", arguments}}));
  PerceptionResult seen = tool.run(result.document, arguments, perception_);
  if (!seen.images.empty()) image_calls_ += (image_calls_.empty() ? "" : ", ") + call_id;
  std::ranges::move(seen.images, std::back_inserter(images_));
  return success("data", std::move(seen.data));
}

rfl::Generic ToolRunner::edit(const OperationSpec& operation, const Generic& arguments) {
  GroupResult edited = apply_one(result.document, {operation.name, arguments}, context_);
  const ProjectDocument before = std::exchange(result.document, std::move(edited.document));
  const std::vector<std::string>& created = edited.operations.front().created_ids;
  Object done;
  done["ok"] = Generic(true);
  done["created_ids"] = Generic(Generic::Array(created.begin(), created.end()));
  const auto view = [&](const ProjectDocument& document) {
    return run_read_tool(document, "get_project", Generic(Object()), context_);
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

Message ToolRunner::take_images() {
  std::vector<Generic> parts = {
      text_part("Frames requested by view_frames (call " + image_calls_ + "):")};
  for (const FrameImage& image : images_) {
    parts.push_back(text_part(image.label));
    parts.push_back(image_part(image.jpeg));
  }
  images_.clear();
  image_calls_.clear();
  return parts_message(std::move(parts));
}

}  // namespace editor
