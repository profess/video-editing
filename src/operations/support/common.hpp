// Helpers shared by operations: lookups, lock and overlap checks, and the sync-lock ripple.
#pragma once

#include <algorithm>
#include <optional>
#include <string>
#include <vector>

#include "operations/operation.hpp"

namespace editor {

/// An item and the track it is on. Valid until tracks or that track's items are added or removed.
struct FoundClip {
  Track& track;
  Clip& clip;
};
struct FoundText {
  Track& track;
  TextItem& item;
};
struct FoundShape {
  Track& track;
  ShapeItem& item;
};

FoundClip find_clip(ProjectDocument& document, const std::string& op, const std::string& clip_id);
/// A clip to change, and where in `clip_ids` it was given.
struct Target {
  Track* track;
  Clip* clip;
  std::string field;
};
/// For operations on many clips: each once, in the order given, and none on a locked track.
std::vector<Target> find_clips(ProjectDocument& document, const std::string& op,
                               const std::vector<std::string>& clip_ids);

FoundText find_text(ProjectDocument& document, const std::string& op, const std::string& text_id);
FoundShape find_shape(ProjectDocument& document, const std::string& op,
                      const std::string& shape_id);
Track& require_track(ProjectDocument& document, const std::string& op, const std::string& id);

/// The given video or audio track, or the main track without an id. With `like`, the track must
/// also be of that track's kind.
Track& clip_track_for(ProjectDocument& document, const std::string& op,
                      const std::optional<std::string>& id, const Track* like = nullptr);

/// The given overlay track, or without an id the usual one (`usual_overlay_track`).
Track& overlay_track_for(ProjectDocument& document, const std::string& op,
                         const std::optional<std::string>& id);

/// Removes the item with this id from a list of clips, texts or shapes and returns it.
template <class Item>
Item take(std::vector<Item>& items, const std::string& id) {
  const auto found =
      std::find_if(items.begin(), items.end(), [&](const Item& item) { return item.id == id; });
  Item item = std::move(*found);
  items.erase(found);
  return item;
}

/// The constant value goes when an animation comes.
void clear_constant(Clip& clip, const std::string& property);
/// For a clip that shows another part of a source: its animations stay where they are on the
/// timeline.
void shift_keyframes(Clip& clip, Ms by);

/// Refuses a clip with points, for edits that only know source times.
void check_no_time_map(const std::string& op, const Clip& clip, const std::string& field);
[[noreturn]] void refuse_time_map(const std::string& op, const Clip& clip,
                                  const std::string& field);

void check_unlocked(const std::string& op, const Track& track);

/// Rejects a clip that overlaps any other clip on `track`.
void check_overlap(const std::string& op, const Track& track, const Clip& clip,
                   const std::string& field);

void check_not_negative(const std::string& op, Ms value, const std::string& field);
void check_min_duration(const ProjectDocument& document, const std::string& op, Ms duration,
                        const std::string& field);

/// Sync-lock ripple (plans/07-a1 §4.5): on the edited tracks and every other unlocked
/// sync-locked track, shifts everything starting at or after `at` by `delta`. Items starting
/// before `at` never move, and locked tracks never move.
///
/// A negative ripple closes `[at + delta, at)`. If a clip on another moving video or audio track
/// is in that range, items would slide into it, so the edit is rejected with `ripple_blocked`.
/// Overlay items may overlap and never block. `advice` ends the message for the agent.
void ripple(ProjectDocument& document, const std::string& op,
            const std::vector<std::string>& edited, Ms at, Ms delta,
            const std::optional<std::string>& excluded_track = std::nullopt,
            const std::string& advice =
                "Use remove_ranges to cut this time from every sync-locked track, or turn off "
                "sync_lock on that track with update_track.");

}  // namespace editor
