// Track operations: add, delete, update and reorder tracks (plans/07-a1 §4.6). List order is the
// visual stacking order, bottom to top; the first video track is the main track.
#include "operations/edits/tracks.hpp"

#include <algorithm>

#include "operations/specs.hpp"
#include "operations/support/common.hpp"
#include "operations/support/make_spec.hpp"

namespace editor {
namespace {

using rfl::DefaultVal;
using rfl::Description;
using Position = rfl::Validator<Ms, rfl::Minimum<0>>;

template <class T>
Track named_track(const std::string& id, const std::string& name, bool sync_lock) {
  T track;
  track.id = id;
  track.name = TrackName(name);
  track.sync_lock = SyncLock(sync_lock);
  return track;
}

struct AddTrackParams {
  Description<"video (clips), audio (sound only), or overlay (text, shapes).",
              rfl::Literal<"video", "audio", "overlay">>
      kind;
  Description<R"(Defaults to "Video N", "Audio N" or "Overlay N".)", std::optional<TrackName>> name;
  Description<"Position in the track list (0 = bottom).", std::optional<Position>> index;
  using SyncLockParam = Description<"Move with ripple edits on other tracks.", bool>;
  DefaultVal<SyncLockParam> sync_lock = SyncLockParam(true);
};

CreatedIds add_track(ProjectDocument& document, const AddTrackParams& p,
                     const EditContext& context) {
  NewTrack track{.kind = p.kind.value().name(), .sync_lock = raw(p.sync_lock)};
  if (const auto& name = p.name.value()) track.name = name->value();
  if (const auto& index = p.index.value()) track.index = index->value();
  return {insert_track(document, "add_track", track, context)};
}

struct DeleteTrackParams {
  Description<"Id of the track to delete.", std::string> track_id;
  DefaultVal<Description<"Delete even if the track is not empty.", bool>> force;
};

CreatedIds delete_track(ProjectDocument& document, const DeleteTrackParams& p,
                        const EditContext& context) {
  const std::string op = "delete_track";
  const Track* found = find_track(document, p.track_id.value());
  // Captions can be made again, so everyone may delete them together.
  const bool captions = found && is_caption_track(*found);
  const bool agent = context.actor == Actor::agent && !captions;
  const bool force = raw(p.force) || captions;
  if (agent && force) {
    throw OperationError(op, "agent_force_delete_not_allowed",
                         "the agent can delete only empty tracks", "force");
  }
  Track& track = require_track(document, op, p.track_id.value());
  check_unlocked(op, track);
  if (is_video(track) &&
      std::count_if(document.tracks.begin(), document.tracks.end(), is_video) == 1) {
    throw OperationError(op, "last_video_track", "a project needs at least one video track",
                         "track_id");
  }
  const auto* clips = clips_of(track);
  const std::size_t count =
      clips ? clips->size() : items_of(track)->size() + shapes_of(track).size();
  if (count > 0 && !force) {
    throw OperationError(
        op, "track_not_empty",
        "track '" + track_name(track) + "' has " + std::to_string(count) + " item(s); " +
            (agent ? "delete or move its items first" : "pass force=true to delete it"),
        "force");
  }
  document.tracks.erase(document.tracks.begin() + (&track - document.tracks.data()));
  return {};
}

struct UpdateTrackParams {
  Description<"Id of the track to change.", std::string> track_id;
  std::optional<TrackName> name;
  Description<"Hide picture or overlays.", std::optional<bool>> hidden;
  Description<"Silence track audio.", std::optional<bool>> muted;
  Description<"Locked tracks cannot be edited.", std::optional<bool>> locked;
  Description<"Move with ripple edits made on other tracks.", std::optional<bool>> sync_lock;
  VolumePercent volume_percent;
  PanPercent pan_percent;
  DuckPercent duck_percent;
};

/// Sets a given value; the usual one removes the field.
template <class Field>
void set_sound(const Field& given, int usual, Field& field) {
  if (given.value()) field = raw(*given.value()) == usual ? Field{} : given;
}

CreatedIds update_track(ProjectDocument& document, const UpdateTrackParams& p, const EditContext&) {
  const std::string op = "update_track";
  Track& track = require_track(document, op, p.track_id.value());
  if (!p.name && !p.hidden.value() && !p.muted.value() && !p.locked.value() &&
      !p.sync_lock.value() && !p.volume_percent.value() && !p.pan_percent.value() &&
      !p.duck_percent.value()) {
    throw OperationError(op, "nothing_to_change", "give at least one field to change");
  }
  track.visit([&](auto& t) {
    if (const auto& hidden = p.hidden.value()) {
      if constexpr (requires { t.hidden; }) {
        t.hidden.value() = *hidden;
      } else {
        throw OperationError(op, "track_kind_mismatch", "audio tracks cannot be hidden", "hidden");
      }
    }
    if (const auto& muted = p.muted.value()) {
      if constexpr (requires { t.muted; }) {
        t.muted.value() = *muted;
      } else {
        throw OperationError(op, "track_kind_mismatch", "overlay tracks cannot be muted", "muted");
      }
    }
    if constexpr (requires { t.duck_percent; }) {
      set_sound(p.volume_percent, 100, t.volume_percent);
      set_sound(p.pan_percent, 0, t.pan_percent);
      set_sound(p.duck_percent, 0, t.duck_percent);
    } else if (p.volume_percent.value() || p.pan_percent.value() || p.duck_percent.value()) {
      throw OperationError(op, "track_kind_mismatch", "overlay tracks have no sound",
                           p.volume_percent.value() ? "volume_percent"
                           : p.pan_percent.value()  ? "pan_percent"
                                                    : "duck_percent");
    }
    if (p.name) t.name = *p.name;
    if (const auto& locked = p.locked.value()) t.locked = Locked(*locked);
    if (const auto& sync_lock = p.sync_lock.value()) t.sync_lock = SyncLock(*sync_lock);
  });
  return {};
}

struct MoveTrackParams {
  Description<"Id of the track to move.", std::string> track_id;
  Description<"Final position in the track list.", Position> index;
};

CreatedIds move_track(ProjectDocument& document, const MoveTrackParams& p, const EditContext&) {
  const std::string op = "move_track";
  auto& tracks = document.tracks;
  const auto from = &require_track(document, op, p.track_id.value()) - tracks.data();
  const Ms to = raw(p.index);
  const Ms last = static_cast<Ms>(tracks.size()) - 1;
  if (to > last) {
    throw OperationError(op, "index_out_of_range", "index must be 0.." + std::to_string(last),
                         "index");
  }
  if (from < to) {
    std::rotate(tracks.begin() + from, tracks.begin() + from + 1, tracks.begin() + to + 1);
  } else {
    std::rotate(tracks.begin() + to, tracks.begin() + from, tracks.begin() + from + 1);
  }
  return {};
}

}  // namespace

std::string insert_track(ProjectDocument& document, const std::string& op, const NewTrack& track,
                         const EditContext& context) {
  auto& tracks = document.tracks;
  const auto same_kind = std::count_if(tracks.begin(), tracks.end(), [&](const Track& other) {
    return track_kind(other) == track.kind;
  });
  const std::string number = std::to_string(same_kind + 1);
  const std::string id = context.new_id();
  const Ms size = static_cast<Ms>(tracks.size());
  Ms index = size;
  Track added;
  if (track.kind == "audio") {
    added = named_track<AudioTrack>(id, track.name.value_or("Audio " + number), track.sync_lock);
  } else if (track.kind == "video") {
    added = named_track<VideoTrack>(id, track.name.value_or("Video " + number), track.sync_lock);
    index = tracks.rend() - std::find_if(tracks.rbegin(), tracks.rend(), is_video);
  } else {
    added =
        named_track<OverlayTrack>(id, track.name.value_or("Overlay " + number), track.sync_lock);
  }
  index = track.index.value_or(index);
  if (index > size) {
    throw OperationError(op, "index_out_of_range", "index must be 0.." + std::to_string(size),
                         "index");
  }
  tracks.insert(tracks.begin() + index, std::move(added));
  return id;
}

std::string insert_clip_track(ProjectDocument& document, const std::string& op,
                              const NewClipTrackParams& new_track, const EditContext& context) {
  NewTrack track{.kind = new_track.kind.name()};
  if (new_track.name) track.name = new_track.name->value();
  return insert_track(document, op, track, context);
}

OperationSpec add_track_spec() {
  return edit_spec<AddTrackParams>(
      "add_track",
      "Add an empty track. A video track goes directly above the topmost video track (below "
      "overlay tracks) unless index is given; an overlay track goes on top; an audio track goes "
      "at the end (audio is mixed, so its position doesn't matter). Returns its id.",
      add_track);
}

OperationSpec delete_track_spec() {
  return edit_spec<DeleteTrackParams>(
      "delete_track",
      "Delete a track. A track with clips or items needs force=true. The caption track can always "
      "be deleted. The last video track cannot "
      "be deleted; deleting the main track makes the next video track the main track.",
      delete_track);
}

OperationSpec update_track_spec() {
  return edit_spec<UpdateTrackParams>(
      "update_track",
      "Rename a track, lock or unlock it, turn its sync-lock on or off, or change its sound: "
      "volume, left and right, or quieter while others are heard. Only the given fields "
      "change. Works on locked tracks (that is how they are unlocked).",
      update_track);
}

OperationSpec move_track_spec() {
  return edit_spec<MoveTrackParams>(
      "move_track",
      "Move a track to a new position in the stacking order (0 = bottom). Moving a video track "
      "below the current main track makes it the main track.",
      move_track);
}

}  // namespace editor
