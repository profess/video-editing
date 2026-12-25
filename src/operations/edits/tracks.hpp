// Creating a track, shared by `add_track` and the operations that place a clip on a new one.
#pragma once

#include <optional>
#include <string>

#include "operations/operation.hpp"

namespace editor {

struct NewTrack {
  /// "video", "audio" or "overlay".
  std::string kind;
  /// Defaults to "Video N", "Audio N" or "Overlay N".
  std::optional<std::string> name;
  /// Position in the track list. Defaults to above the topmost video track for a video track,
  /// and to the end for the others.
  std::optional<Ms> index;
  bool sync_lock = true;
};

/// Adds an empty track and returns its id. Invalidates references to tracks.
std::string insert_track(ProjectDocument& document, const std::string& op, const NewTrack& track,
                         const EditContext& context);

/// Params of a track created as part of placing a clip.
struct NewClipTrackParams {
  rfl::Literal<"video", "audio"> kind;
  std::optional<TrackName> name;
};
using NewClipTrack = std::optional<
    rfl::Description<"Create a track for this clip as part of its placement.", NewClipTrackParams>>;

/// Rejects params that give both `track_id` and `new_track`.
template <class Params>
void check_one_destination(const std::string& op, const Params& params) {
  if (params.track_id.value() && params.new_track) {
    throw OperationError(op, "params_invalid", "give track_id or new_track, not both");
  }
}

/// Creates the track described by `new_track` for a clip and returns its id.
std::string insert_clip_track(ProjectDocument& document, const std::string& op,
                              const NewClipTrackParams& new_track, const EditContext& context);

}  // namespace editor
