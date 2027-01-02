#include "operations/support/common.hpp"

#include <algorithm>
#include <utility>

#include "document/effects.hpp"
#include "document/time_map.hpp"

namespace editor {
namespace {

std::string span(Ms start, Ms end) {
  return std::to_string(start) + "-" + std::to_string(end) + " ms";
}

std::string label(const Track& track) { return "track '" + track_name(track) + "'"; }

bool contains(const std::vector<std::string>& ids, const std::string& id) {
  return std::find(ids.begin(), ids.end(), id) != ids.end();
}

}  // namespace

FoundClip find_clip(ProjectDocument& document, const std::string& op, const std::string& clip_id) {
  for (Track& track : document.tracks) {
    if (auto* clips = clips_of(track)) {
      for (Clip& clip : *clips) {
        if (clip.id == clip_id) return {track, clip};
      }
    }
  }
  throw OperationError(op, "clip_not_found", "no clip with id " + clip_id, "clip_id");
}

std::vector<Target> find_clips(ProjectDocument& document, const std::string& op,
                               const std::vector<std::string>& clip_ids) {
  std::vector<Target> targets;
  for (std::size_t i = 0; i < clip_ids.size(); ++i) {
    const std::string& id = clip_ids[i];
    if (std::ranges::any_of(targets, [&](const Target& t) { return t.clip->id == id; })) continue;
    const std::string field = "clip_ids." + std::to_string(i);
    try {
      const auto [track, clip] = find_clip(document, op, id);
      targets.push_back({&track, &clip, field});
    } catch (const OperationError& error) {
      throw OperationError(op, error.rule, error.what(), field);
    }
    check_unlocked(op, *targets.back().track);
  }
  return targets;
}

FoundText find_text(ProjectDocument& document, const std::string& op, const std::string& text_id) {
  for (Track& track : document.tracks) {
    if (auto* items = items_of(track)) {
      for (TextItem& item : *items) {
        if (item.id == text_id) return {track, item};
      }
    }
  }
  throw OperationError(op, "text_not_found", "no text item with id " + text_id, "text_id");
}

FoundShape find_shape(ProjectDocument& document, const std::string& op,
                      const std::string& shape_id) {
  for (Track& track : document.tracks) {
    for (ShapeItem& item : shapes_of(track)) {
      if (item.id == shape_id) return {track, item};
    }
  }
  throw OperationError(op, "shape_not_found", "no shape with id " + shape_id, "shape_id");
}

Track& require_track(ProjectDocument& document, const std::string& op, const std::string& id) {
  if (Track* track = find_track(document, id)) return *track;
  throw OperationError(op, "track_not_found", "no track with id " + id, "track_id");
}

Track& clip_track_for(ProjectDocument& document, const std::string& op,
                      const std::optional<std::string>& id, const Track* like) {
  if (!id) return main_track(document);
  Track& track = require_track(document, op, *id);
  if (is_overlay(track) || (like && track_kind(track) != track_kind(*like))) {
    const std::string expected = like ? track_kind(*like) + " tracks" : "video or audio tracks";
    throw OperationError(
        op, "track_kind_mismatch",
        label(track) + " is a " + track_kind(track) + " track; this clip goes on " + expected,
        "track_id");
  }
  return track;
}

Track& overlay_track_for(ProjectDocument& document, const std::string& op,
                         const std::optional<std::string>& id) {
  if (!id) {
    const Track* usual = usual_overlay_track(document);
    if (!usual) {
      throw OperationError(op, "no_overlay_track",
                           "there is no overlay track above the main track; call "
                           "add_track(kind='overlay') first",
                           "track_id");
    }
    return *find_track(document, track_id(*usual));
  }
  Track& track = require_track(document, op, *id);
  if (!is_overlay(track)) {
    throw OperationError(op, "track_kind_mismatch",
                         label(track) + " is a " + track_kind(track) +
                             " track; text and shapes go on overlay tracks",
                         "track_id");
  }
  return track;
}

void shift_keyframes(Clip& clip, Ms by) {
  if (std::optional<std::vector<Animation>> animations = clip.animations.value()) {
    for (Animation& animation : *animations) {
      for (Keyframe& keyframe : animation.keyframes) keyframe.at_ms += by;
    }
    clip.animations = std::move(animations);
  }
  shift_amount_keyframes(clip, by);
}

void shift_amount_keyframes(Clip& clip, Ms by) {
  std::optional<std::vector<Effect>> effects = clip.effects.value();
  if (!effects) return;
  for (Effect& effect : *effects) {
    if (!is_amount_animated(effect)) continue;
    std::vector<Keyframe> keyframes = amount_keyframes(effect);
    for (Keyframe& keyframe : keyframes) keyframe.at_ms += by;
    set_amount_keyframes(effect, std::move(keyframes));
  }
  clip.effects = std::move(effects);
}

void refuse_time_map(const std::string& op, const Clip& clip, const std::string& field) {
  throw OperationError(
      op, "time_map_fixed",
      "clip " + clip.id +
          (is_freeze(clip) ? " is a still picture; only its length can be made shorter"
                           : " has a changing speed; set it to normal first (retime_clip, mode "
                             "normal)"),
      field);
}

void check_no_time_map(const std::string& op, const Clip& clip, const std::string& field) {
  if (has_time_map(clip)) refuse_time_map(op, clip, field);
}

void check_unlocked(const std::string& op, const Track& track) {
  if (!is_locked(track)) return;
  throw OperationError(
      op, "track_locked",
      label(track) + " (" + track_id(track) + ") is locked; unlock it with update_track first",
      "track_id");
}

void check_overlap(const std::string& op, const Track& track, const Clip& clip,
                   const std::string& field) {
  for (const Clip& other : *clips_of(track)) {
    if (other.id == clip.id) continue;
    if (clip.timeline_start_ms < end_ms(other) && other.timeline_start_ms < end_ms(clip)) {
      throw OperationError(op, "overlap",
                           "clip would overlap clip " + other.id + " (" +
                               span(other.timeline_start_ms, end_ms(other)) + ")",
                           field);
    }
  }
}

void check_not_negative(const std::string& op, Ms value, const std::string& field) {
  if (value < 0) throw OperationError(op, "negative_time", field + " must be >= 0", field);
}

void check_min_duration(const ProjectDocument& document, const std::string& op, Ms duration,
                        const std::string& field) {
  const Ms minimum = min_duration_ms(document);
  if (duration >= minimum) return;
  throw OperationError(op, "too_short",
                       "duration " + std::to_string(duration) + " ms is shorter than one frame (" +
                           std::to_string(minimum) + " ms)",
                       field);
}

void ripple(ProjectDocument& document, const std::string& op,
            const std::vector<std::string>& edited, Ms at, Ms delta,
            const std::optional<std::string>& excluded_track, const std::string& advice) {
  if (delta == 0) return;
  std::vector<Track*> moving;
  for (Track& track : document.tracks) {
    if (is_locked(track) || track_id(track) == excluded_track) continue;
    if (is_sync_locked(track) || contains(edited, track_id(track))) moving.push_back(&track);
  }
  if (delta < 0) {
    const Ms closed_start = at + delta;
    for (const Track* track : moving) {
      if (is_overlay(*track) || contains(edited, track_id(*track))) continue;
      for (const Clip& clip : *clips_of(*track)) {
        if (clip.timeline_start_ms >= at || end_ms(clip) <= closed_start) continue;
        throw OperationError(op, "ripple_blocked",
                             "closing the gap " + span(closed_start, at) +
                                 " would move clips on sync-locked " + label(*track) + " (" +
                                 track_id(*track) + ") into clip " + clip.id + " (" +
                                 span(clip.timeline_start_ms, end_ms(clip)) + "). " + advice);
      }
    }
  }
  const auto shift = [&](auto&& entries) {
    for (auto& entry : entries) {
      if (entry.timeline_start_ms >= at) entry.timeline_start_ms += delta;
    }
  };
  for (Track* track : moving) {
    if (auto* clips = clips_of(*track)) {
      shift(*clips);
    } else {
      shift(*items_of(*track));
      shift(shapes_of(*track));
    }
  }
}

}  // namespace editor
