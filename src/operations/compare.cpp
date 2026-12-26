#include "operations/compare.hpp"

#include <algorithm>
#include <map>
#include <rfl/json.hpp>
#include <tuple>
#include <utility>

#include "document/timeline.hpp"
#include "operations/support/params.hpp"

namespace editor {
namespace {

struct Located {
  DocumentChange change;  // without `kind` and `also_moved`
  std::string track_id;
  /// The clip or text as JSON, without where it starts.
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
      for (const TextItem& item : *items) {
        found.push_back({{.id = item.id,
                          .item = DocumentChange::Item::text,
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

const Located* find(const std::vector<Located>& all, const std::string& id) {
  const auto found =
      std::ranges::find(all, id, [](const Located& where) { return where.change.id; });
  return found == all.end() ? nullptr : &*found;
}

DocumentChange with(DocumentChange change, ChangeKind kind, bool also_moved = false) {
  change.kind = kind;
  change.also_moved = also_moved;
  return change;
}

auto settings_of(const Track& track) {
  return track.visit([](const auto& t) {
    bool hidden = false;
    bool muted = false;
    if constexpr (requires { t.hidden; }) hidden = raw(t.hidden);
    if constexpr (requires { t.muted; }) muted = raw(t.muted);
    return std::tuple(raw(t.name), raw(t.locked), raw(t.sync_lock), hidden, muted);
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
  std::vector<DocumentChange> changes;
  for (const Located& where : now) {
    const Located* was = find(old, where.change.id);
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
    if (!find(now, where.change.id)) changes.push_back(with(where.change, ChangeKind::removed));
  }
  compare_tracks(before, after, changes);
  return changes;
}

}  // namespace editor
