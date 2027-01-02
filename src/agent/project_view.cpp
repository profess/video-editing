#include "agent/project_view.hpp"

#include <algorithm>
#include <map>
#include <set>

#include "agent/json_text.hpp"
#include "document/generic.hpp"
#include "operations/compare.hpp"
#include "operations/registry.hpp"

namespace editor {
namespace {

using Object = rfl::Generic::Object;
using Array = rfl::Generic::Array;
using rfl::Generic;

constexpr std::size_t kMaxListedChanges = 30;

Object full_view(const ProjectDocument& document) {
  return run_read_tool(document, "get_project", Generic(Object()), {}).to_object().value();
}

std::vector<ViewedItem> items_of_view(const Object& project) {
  std::vector<ViewedItem> items;
  const auto add = [&](const char* list, const char* id, ItemKind kind) {
    if (project.count(list) == 0) return;  // `shapes` is only there if there are any
    const Array entries = project.at(list).to_array().value();
    for (const Generic& entry : entries) {
      const Object item = entry.to_object().value();
      items.push_back({item.at(id).to_string().value(), kind, item});
    }
  };
  add("clips", "clip_id", ItemKind::clip);
  add("texts", "text_id", ItemKind::text);
  add("shapes", "shape_id", ItemKind::shape);
  std::ranges::stable_sort(items, {}, [](const ViewedItem& item) {
    return item.fields.at("timeline_start_ms").to_int64().value();
  });
  return items;
}

/// The volume of the whole video, if it is set.
void add_sound(const Object& project, Object& view) {
  if (project.count("sound") > 0) view["sound"] = project.at("sound");
}

std::size_t item_count(const Track& track) {
  if (const auto* clips = clips_of(track)) return clips->size();
  return items_of(track)->size() + shapes_of(track).size();
}

std::size_t item_count(const ProjectDocument& document) {
  std::size_t count = 0;
  for (const Track& track : document.tracks) {
    if (!is_caption_track(track)) count += item_count(track);  // shown as a number only
  }
  return count;
}

/// The project without its clips, texts and shapes. A track says how many it has, and shows two.
Generic outline_of(const ProjectDocument& document) {
  Object view = full_view(document);
  const std::vector<ViewedItem> items = items_of_view(view);
  Array tracks;
  const Array all = view.at("tracks").to_array().value();
  for (const Generic& entry : all) {
    Object track = entry.to_object().value();
    if (track.count("captions") > 0) {
      tracks.emplace_back(track);
      continue;
    }
    const std::string id = track.at("id").to_string().value();
    std::vector<const ViewedItem*> own;
    for (const ViewedItem& item : items) {
      if (item.fields.at("track_id").to_string().value() == id) own.push_back(&item);
    }
    track["item_count"] = Generic(static_cast<std::int64_t>(own.size()));
    if (!own.empty()) {
      track["first_item"] = Generic(own.front()->fields);
      track["last_item"] = Generic(own.back()->fields);
    }
    tracks.emplace_back(track);
  }
  Object outline = object({{"settings", view.at("settings")},
                           {"duration_ms", view.at("duration_ms")},
                           {"tracks", tracks},
                           {"note", std::to_string(items.size()) +
                                        " clips, texts and shapes. Use get_clips to see those in "
                                        "a time range."}})
                       .to_object()
                       .value();
  add_sound(view, outline);
  return Generic(outline);
}

}  // namespace

bool is_large(const ProjectDocument& document) { return item_count(document) > kMaxListedItems; }

Generic project_view(const ProjectDocument& document) {
  return is_large(document) ? outline_of(document) : Generic(full_view(document));
}

std::vector<ViewedItem> items_view(const ProjectDocument& document) {
  return items_of_view(full_view(document));
}

namespace {

/// How many captions are new, different or gone.
std::int64_t changed_captions(const ProjectDocument& before, const ProjectDocument& after) {
  std::int64_t count = 0;
  for (const DocumentChange& change : compare_documents(before, after)) {
    if (change.item == DocumentChange::Item::captions) count += change.count;
  }
  return count;
}

}  // namespace

Generic changes_view(const ProjectDocument& before, const ProjectDocument& after) {
  const Object view = full_view(after);
  std::map<std::string, std::string> old_text;
  const std::vector<ViewedItem> old_items = items_view(before);
  for (const ViewedItem& item : old_items) old_text[item.id] = json_text(Generic(item.fields));
  Array changed;
  std::set<std::string> present;
  std::size_t changed_count = 0;
  for (const ViewedItem& item : items_of_view(view)) {
    present.insert(item.id);
    const auto old = old_text.find(item.id);
    if (old != old_text.end() && old->second == json_text(Generic(item.fields))) continue;
    if (++changed_count <= kMaxListedChanges) changed.emplace_back(item.fields);
  }
  Array removed;
  std::size_t removed_count = 0;
  for (const ViewedItem& item : old_items) {
    if (present.contains(item.id)) continue;
    if (++removed_count <= kMaxListedChanges) removed.emplace_back(item.id);
  }
  Object changes =
      object({{"duration_ms", view.at("duration_ms")},
              {"tracks", view.at("tracks")},
              {"changed", changed},
              {"more_changed", static_cast<std::int64_t>(changed_count - changed.size())},
              {"removed_ids", removed},
              {"more_removed", static_cast<std::int64_t>(removed_count - removed.size())}})
          .to_object()
          .value();
  add_sound(view, changes);
  if (const std::int64_t captions = changed_captions(before, after); captions > 0) {
    changes["changed_captions"] = Generic(captions);
  }
  if (raw(before.settings.width) != raw(after.settings.width) ||
      raw(before.settings.height) != raw(after.settings.height)) {
    changes["settings"] = view.at("settings");
  }
  return Generic(changes);
}

}  // namespace editor
