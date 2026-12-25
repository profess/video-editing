#include <algorithm>

#include "operations/edits/tracks.hpp"
#include "operations/specs.hpp"
#include "operations/support/common.hpp"
#include "operations/support/make_spec.hpp"
#include "operations/support/placement.hpp"

namespace editor {
namespace {

using rfl::DefaultVal;
using rfl::Description;

struct AddClipParams {
  Description<"Id of the asset to place.", std::string> asset_id;
  Description<"Where the clip starts on the timeline (ms). Omit to append after the last clip.",
              std::optional<Ms>>
      timeline_start_ms;
  DefaultVal<Description<"Start of the used range within the asset (ms).", Ms>> source_in_ms;
  Description<"End of the used range within the asset (ms). Omit for the asset's end.",
              std::optional<Ms>>
      source_out_ms;
  DefaultVal<Description<"Move other clips to make room instead of failing.", bool>> make_room;
  Description<
      "Video or audio track to place it on. Omit for the main track (the bottom video track).",
      std::optional<std::string>>
      track_id;
  NewClipTrack new_track;

  void check(const std::string& op) const { check_one_destination(op, *this); }
};

CreatedIds add_clip(ProjectDocument& document, const AddClipParams& p, const EditContext& context) {
  const std::string op = "add_clip";
  std::optional<std::string> destination = p.track_id.value();
  CreatedIds created;
  if (p.new_track) {
    destination = insert_clip_track(document, op, p.new_track->value(), context);
    created.push_back(*destination);
  }
  Track& track = clip_track_for(document, op, destination);
  check_unlocked(op, track);

  const AssetInfo* asset = find_asset(context.assets, p.asset_id.value());
  if (!asset) {
    throw OperationError(op, "asset_not_found", "no asset with id " + p.asset_id.value(),
                         "asset_id");
  }
  if (is_audio(track) && !asset->has_audio) {
    throw OperationError(op, "asset_has_no_audio", "this asset has no audio for an audio track",
                         "asset_id");
  }
  if (is_video(track) && !asset->has_video) {
    throw OperationError(op, "asset_has_no_video",
                         "this asset is audio only; place it on an audio track", "asset_id");
  }

  Clip clip{.asset_id = asset->id,
            .source_in_ms = raw(p.source_in_ms),
            .source_out_ms = p.source_out_ms.value().value_or(asset->duration_ms)};
  if (clip.source_in_ms < 0 || clip.source_out_ms > asset->duration_ms ||
      clip.source_in_ms >= clip.source_out_ms) {
    throw OperationError(
        op, "source_range_invalid",
        "source range must satisfy 0 <= in < out <= " + std::to_string(asset->duration_ms) + " ms",
        "source_in_ms");
  }
  check_min_duration(document, op, duration_ms(clip), "source_out_ms");

  auto& clips = *clips_of(track);
  const auto& start = p.timeline_start_ms.value();
  if (start) {
    clip.timeline_start_ms = *start;
  } else {
    for (const Clip& other : clips) {
      clip.timeline_start_ms = std::max(clip.timeline_start_ms, end_ms(other));
    }
  }
  check_not_negative(op, clip.timeline_start_ms, "timeline_start_ms");
  if (raw(p.make_room) && start) {
    clip.timeline_start_ms = make_room(document, op, track, *start, duration_ms(clip));
  }
  clip.id = context.new_id();
  if (!raw(p.make_room)) check_overlap(op, track, clip, "timeline_start_ms");
  created.push_back(clip.id);
  clips.push_back(std::move(clip));
  return created;
}

}  // namespace

OperationSpec add_clip_spec() {
  return edit_spec<AddClipParams>(
      "add_clip",
      "Place a range of an uploaded asset on a video track (or an audio track, where only its "
      "sound plays). Returns the new clip's id. With make_room=false it fails if it would overlap "
      "an existing clip. With make_room=true it never fails on overlap: placed inside a clip, it "
      "is inserted at that clip's nearest edge and everything after moves right (on this track "
      "and every sync-locked track); placed in a gap that is too short, later clips move right "
      "just enough.",
      add_clip);
}

}  // namespace editor
