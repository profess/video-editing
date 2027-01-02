#include "agent/tool_runner.hpp"

#include <algorithm>
#include <iterator>
#include <rfl/json.hpp>
#include <utility>

#include "agent/project_view.hpp"
#include "agent/tools/planned_edits.hpp"
#include "document/generic.hpp"
#include "operations/registry.hpp"

namespace editor {
namespace {

using Object = rfl::Generic::Object;
using rfl::Generic;

constexpr std::size_t kMaxListedIds = 30;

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

/// The model isn't told about `searched`: only the app knows where faces were looked for.
void check_mask(const Generic& arguments) {
  const Object fields = arguments.to_object().value();
  if (fields.count("mask") == 0) return;
  const auto mask = fields.at("mask").to_object();
  if (mask && mask->count("searched") > 0) {
    throw OperationError("set_mask", "params_invalid", "unknown field", "mask.searched");
  }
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
  const PlannedEditTool* planned = find_by_name(planned_edit_tools(), call.name);
  if (!operation && !tool && !planned) {
    throw OperationError(call.name, "unknown_tool", "no tool named '" + call.name + "'");
  }
  const Generic arguments = parse_arguments(call);
  if (tool) return look(*tool, call.id, arguments);
  if (planned) return planned_edit(*planned, arguments);
  if (call.name == "get_project") return success("data", project_view(result.document));
  if (operation->read) {
    return success("data", run_read_tool(result.document, call.name, arguments, context_));
  }
  if (call.name == "set_mask") check_mask(arguments);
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
  const std::vector<std::string>& created = edited.operations.front().created_ids;
  const std::size_t listed = std::min(created.size(), kMaxListedIds);
  Object answer;
  answer["ok"] = Generic(true);
  answer["created_ids"] = Generic(
      Generic::Array(created.begin(), created.begin() + static_cast<std::ptrdiff_t>(listed)));
  if (listed < created.size()) {
    answer["more_created"] = Generic(static_cast<std::int64_t>(created.size() - listed));
  }
  return accept(std::move(edited), std::move(answer));
}

rfl::Generic ToolRunner::planned_edit(const PlannedEditTool& tool, const Generic& arguments) {
  const PlannedEdit edit =
      tool.plan(result.document, arguments, perception_.footage, context_.assets);
  Object answer;
  answer["ok"] = Generic(true);
  if (edit.removed_ms) {
    answer["cut"] = object({{"ranges", edit.count.value_or(0)}, {"removed_ms", *edit.removed_ms}});
  } else {
    Object made;
    if (edit.count) made["count"] = Generic(*edit.count);
    for (const auto& [name, detail] : edit.details) made[name] = detail;
    answer[edit.made] = Generic(made);
  }
  for (const auto& [name, note] : edit.notes) answer[name] = note;
  if (edit.requests.empty()) return Generic(answer);
  return accept(apply_group(result.document, edit.requests, context_), std::move(answer));
}

rfl::Generic ToolRunner::accept(GroupResult edited, Object answer) {
  const ProjectDocument before = std::exchange(result.document, std::move(edited.document));
  if (is_large(result.document)) {
    answer["changes"] = changes_view(before, result.document);
  } else {
    answer["project"] = project_view(result.document);
  }
  std::ranges::move(edited.operations, std::back_inserter(result.operations));
  return Generic(answer);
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
