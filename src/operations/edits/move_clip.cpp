#include "operations/edits/tracks.hpp"
#include "operations/specs.hpp"
#include "operations/support/common.hpp"
#include "operations/support/cut_range.hpp"
#include "operations/support/make_spec.hpp"
#include "operations/support/placement.hpp"

namespace editor {
namespace {

using rfl::DefaultVal;
using rfl::Description;

struct MoveClipParams {
  Description<"Id of the clip to move.", std::string> clip_id;
  Description<"New start time on the timeline (ms).", Ms> timeline_start_ms;
  DefaultVal<Description<"Move other clips to make room instead of failing.", bool>> make_room;
  DefaultVal<Description<"Cut away what lies there on that track instead of failing.", bool>>
      overwrite;
  Description<
      "Track to move it to (same kind: video to video, audio to audio). Omit to keep it on its "
      "current track. Moving to another track leaves a gap where it was.",
      std::optional<std::string>>
      track_id;
  NewClipTrack new_track;

  void check(const std::string& op) const {
    check_one_destination(op, *this);
    check_one_way(op, raw(make_room), raw(overwrite));
  }
};

CreatedIds move_clip(ProjectDocument& document, const MoveClipParams& p,
                     const EditContext& context) {
  const std::string op = "move_clip";
  const std::string& clip_id = p.clip_id.value();
  std::optional<std::string> destination = p.track_id.value();
  CreatedIds created;
  {
    const Track& current = find_clip(document, op, clip_id).track;
    check_unlocked(op, current);
    if (p.new_track) {
      const NewClipTrackParams& new_track = p.new_track->value();
      if (new_track.kind.name() != track_kind(current)) {
        throw OperationError(op, "track_kind_mismatch", "new track must match the clip kind",
                             "new_track");
      }
      destination = insert_clip_track(document, op, new_track, context);
      created.push_back(*destination);
    }
  }
  // Looked up again: a new track invalidates references.
  Track& source = find_clip(document, op, clip_id).track;
  Track& target = destination ? clip_track_for(document, op, destination, &source) : source;
  check_unlocked(op, target);

  const bool same_track = &target == &source;
  const Ms start = p.timeline_start_ms.value();
  Clip clip = take(*clips_of(source), clip_id);
  if (raw(p.make_room)) {
    clip.timeline_start_ms =
        make_room(document, op, target, start, duration_ms(clip), same_track ? &clip : nullptr,
                  same_track ? std::nullopt : std::optional(track_id(source)));
  } else {
    check_not_negative(op, start, "timeline_start_ms");
    clip.timeline_start_ms = start;
    if (raw(p.overwrite)) {
      cut_range(document, target, start, end_ms(clip), context, created);
    } else {
      check_overlap(op, target, clip, "timeline_start_ms");
    }
  }
  clips_of(target)->push_back(std::move(clip));
  return created;
}

}  // namespace

OperationSpec move_clip_spec() {
  return edit_spec<MoveClipParams>(
      "move_clip",
      "Move a clip to a new start time, measured on the timeline as it is now. With "
      "make_room=false the clip must not overlap any other clip. With make_room=true it never "
      "fails on overlap: placed inside another clip it is inserted at that clip's nearest edge (a "
      "reorder: its old slot closes, and everything after the insert point moves right); placed "
      "in empty space it lands exactly there and later clips move right just enough. Use "
      "make_room=true to reorder clips, e.g. timeline_start_ms=0 to move a clip to the beginning.",
      move_clip);
}

}  // namespace editor
