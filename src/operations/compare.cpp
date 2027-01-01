#include "operations/compare.hpp"

#include <algorithm>
#include <map>
#include <rfl/json.hpp>
#include <tuple>
#include <unordered_map>
#include <utility>

#include "document/properties.hpp"
#include "document/timeline.hpp"
#include "operations/support/params.hpp"

namespace editor {
namespace {

struct Located {
  DocumentChange change;  // without `kind` and `also_moved`
  std::string track_id;
  /// The item as JSON, without where it starts.
  std::string content;
};

std::string label(const Track& track) { return track_name(track) + " (" + track_kind(track) + ")"; }

template <class Item>
std::string content(Item item) {
  item.timeline_start_ms = 0;
  return rfl::json::write(item);
}

std::vector<Located> locate_all(const ProjectDocument& document) {
  std::vector<Located> found;
  for (const Track& track : document.tracks) {
    if (const std::vector<Clip>* clips = clips_of(track)) {
      for (const Clip& clip : *clips) {
        found.push_back({{.id = clip.id,
                          .item = DocumentChange::Item::clip,
                          .track = label(track),
                          .asset_id = clip.asset_id,
                          .start_ms = clip.timeline_start_ms},
                         track_id(track),
                         content(clip)});
      }
    } else if (const std::vector<TextItem>* items = items_of(track)) {
      for (const ShapeItem& shape : shapes_of(track)) {
        found.push_back({{.id = shape.id,
                          .item = DocumentChange::Item::shape,
                          .track = label(track),
                          .text = shape.shape.name(),
                          .start_ms = shape.timeline_start_ms},
                         track_id(track),
                         content(shape)});
      }
      const auto kind =
          is_caption_track(track) ? DocumentChange::Item::captions : DocumentChange::Item::text;
      for (const TextItem& item : *items) {
        found.push_back({{.id = item.id,
                          .item = kind,
                          .track = label(track),
                          .text = item.text,
                          .start_ms = item.timeline_start_ms},
                         track_id(track),
                         content(item)});
      }
    }
  }
  return found;
}

using ById = std::unordered_map<std::string, const Located*>;

ById by_id(const std::vector<Located>& all) {
  ById places;
  for (const Located& where : all) places.emplace(where.change.id, &where);
  return places;
}

const Located* find(const ById& all, const std::string& id) {
  const auto found = all.find(id);
  return found == all.end() ? nullptr : found->second;
}

/// Hundreds of captions as one line for each kind of change.
std::vector<DocumentChange> count_captions(const std::vector<DocumentChange>& all) {
  std::vector<DocumentChange> changes;
  std::map<ChangeKind, DocumentChange> captions;
  for (const DocumentChange& change : all) {
    if (change.item != DocumentChange::Item::captions) {
      changes.push_back(change);
      continue;
    }
    const auto [entry, first] = captions.emplace(change.kind, change);
    if (first) {
      entry->second.id = "captions";
      entry->second.also_moved = false;
      entry->second.text.clear();
    } else {
      ++entry->second.count;
      entry->second.start_ms = std::min(entry->second.start_ms, change.start_ms);
    }
  }
  for (const auto& [kind, change] : captions) changes.push_back(change);
  return changes;
}

DocumentChange with(DocumentChange change, ChangeKind kind, bool also_moved = false) {
  change.kind = kind;
  change.also_moved = also_moved;
  return change;
}

auto settings_of(const Track& track) {
  const TrackSound sound = sound_of(track);
  return track.visit([&](const auto& t) {
    bool hidden = false;
    bool muted = false;
    if constexpr (requires { t.hidden; }) hidden = raw(t.hidden);
    if constexpr (requires { t.muted; }) muted = raw(t.muted);
    return std::tuple(raw(t.name), raw(t.locked), raw(t.sync_lock), hidden, muted,
                      sound.volume_percent, sound.pan_percent, sound.duck_percent);
  });
}

/// The place of each track among those that are in both documents.
std::map<std::string, int> order(const ProjectDocument& document, const ProjectDocument& other) {
  std::map<std::string, int> places;
  for (const Track& track : document.tracks) {
    if (find_track(other, track_id(track))) {
      places.emplace(track_id(track), static_cast<int>(places.size()));
    }
  }
  return places;
}

void compare_tracks(const ProjectDocument& before, const ProjectDocument& after,
                    std::vector<DocumentChange>& changes) {
  const auto add = [&](const Track& track, ChangeKind kind, bool also_moved = false) {
    changes.push_back({.id = track_id(track),
                       .item = DocumentChange::Item::track,
                       .kind = kind,
                       .also_moved = also_moved,
                       .track = label(track)});
  };
  const auto old_order = order(before, after);
  const auto new_order = order(after, before);
  for (const Track& track : after.tracks) {
    const Track* previous = find_track(before, track_id(track));
    if (!previous) {
      add(track, ChangeKind::created);
      continue;
    }
    const bool moved = old_order.at(track_id(track)) != new_order.at(track_id(track));
    if (settings_of(*previous) != settings_of(track)) {
      add(track, ChangeKind::changed, moved);
    } else if (moved) {
      add(track, ChangeKind::moved);
    }
  }
  for (const Track& track : before.tracks) {
    if (!find_track(after, track_id(track))) add(track, ChangeKind::removed);
  }
}

}  // namespace

std::vector<DocumentChange> compare_documents(const ProjectDocument& before,
                                              const ProjectDocument& after) {
  const std::vector<Located> old = locate_all(before);
  const std::vector<Located> now = locate_all(after);
  const ById old_places = by_id(old);
  const ById new_places = by_id(now);
  std::vector<DocumentChange> changes;
  for (const Located& where : now) {
    const Located* was = find(old_places, where.change.id);
    if (!was) {
      changes.push_back(with(where.change, ChangeKind::created));
      continue;
    }
    const bool moved =
        was->change.start_ms != where.change.start_ms || was->track_id != where.track_id;
    if (was->content != where.content) {
      changes.push_back(with(where.change, ChangeKind::changed, moved));
    } else if (moved) {
      changes.push_back(with(where.change, ChangeKind::moved));
    }
  }
  for (const Located& where : old) {
    if (!find(new_places, where.change.id))
      changes.push_back(with(where.change, ChangeKind::removed));
  }
  changes = count_captions(changes);
  compare_tracks(before, after, changes);
  if (master_volume_percent(before) != master_volume_percent(after)) {
    changes.push_back(
        {.id = "project", .item = DocumentChange::Item::project, .text = "Volume of the video"});
  }
  return changes;
}

}  // namespace editor
