// The clips, texts and shapes of a project that is too large to be sent whole.
#include <algorithm>

#include "agent/project_view.hpp"
#include "agent/tools/perception_common.hpp"
#include "agent/tools/perception_specs.hpp"

namespace editor {
namespace {

using rfl::Description;
using rfl::Generic;
using Object = rfl::Generic::Object;
using Array = rfl::Generic::Array;

constexpr std::size_t kMaxItems = 100;

struct GetClipsParams {
  Description<"Only this track. Default: all tracks.", std::optional<std::string>> track_id;
  Start start_ms;
  End end_ms;

  void check(const std::string& op) const {
    if (raw(end_ms) <= raw(start_ms)) {
      throw OperationError(op, "params_invalid", "end_ms must be greater than start_ms");
    }
  }
};

PerceptionResult get_clips(const ProjectDocument& document, const GetClipsParams& p,
                           PerceptionContext& /*context*/) {
  const std::optional<std::string>& track = p.track_id.value();
  if (track && !find_track(document, *track)) {
    throw OperationError("get_clips", "track_not_found", "no track with id " + *track, "track_id");
  }
  std::vector<ViewedItem> items = items_view(document);
  std::erase_if(items, [&](const ViewedItem& item) {
    const auto time = [&](const char* field) { return item.fields.at(field).to_int64().value(); };
    return (track && item.fields.at("track_id").to_string().value() != *track) ||
           time("timeline_end_ms") <= raw(p.start_ms) || time("timeline_start_ms") >= raw(p.end_ms);
  });
  Array clips;
  Array texts;
  Array shapes;
  for (std::size_t i = 0; i < std::min(items.size(), kMaxItems); ++i) {
    const ItemKind kind = items[i].kind;
    Array& list = kind == ItemKind::clip ? clips : kind == ItemKind::text ? texts : shapes;
    list.emplace_back(items[i].fields);
  }
  Object data;
  data["clips"] = Generic(clips);
  data["texts"] = Generic(texts);
  if (!shapes.empty()) data["shapes"] = Generic(shapes);
  if (items.size() > kMaxItems) {
    data["truncated_at_ms"] = items[kMaxItems].fields.at("timeline_start_ms");
  }
  return {Generic(data), {}};
}

}  // namespace

PerceptionTool get_clips_spec() {
  return tool<GetClipsParams>("get_clips",
                              "List the clips, texts and shapes that touch a time range of the "
                              "timeline, as get_project shows "
                              "them. Use it if get_project gives only an outline.",
                              get_clips);
}

}  // namespace editor
