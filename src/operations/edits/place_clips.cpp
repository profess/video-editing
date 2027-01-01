// Places many clips at exact times in one step, as for an edit to music (plan 10 §4.2).
#include <algorithm>
#include <utility>

#include "operations/edits/tracks.hpp"
#include "operations/specs.hpp"
#include "operations/support/common.hpp"
#include "operations/support/make_spec.hpp"
#include "operations/support/placement.hpp"

namespace editor {
namespace {

using rfl::Description;

struct PlacedClip {
  Description<"Id of the asset to place.", std::string> asset_id;
  Description<"Start of the used range within the asset (ms).", Ms> source_in_ms;
  Description<"End of the used range within the asset (ms).", Ms> source_out_ms;
  Description<"Where the clip starts on the timeline (ms).", Ms> timeline_start_ms;
};

struct PlaceClipsParams {
  using Clips = rfl::Validator<std::vector<PlacedClip>,
                               rfl::Size<rfl::AllOf<rfl::Minimum<1>, rfl::Maximum<200>>>>;
  Description<"The clips, each at its own time.", Clips> clips = Clips(std::vector<PlacedClip>(1));
  Description<
      "Video or audio track to place them on. Omit for the main track (the bottom video track).",
      std::optional<std::string>>
      track_id;
  NewClipTrack new_track;

  void check(const std::string& op) const { check_one_destination(op, *this); }
};

/// Rejects new clips that overlap each other.
void check_apart(const std::string& op, const std::vector<Clip>& clips) {
  std::vector<std::size_t> order(clips.size());
  for (std::size_t i = 0; i < order.size(); ++i) order[i] = i;
  std::ranges::stable_sort(order, {}, [&](std::size_t i) { return clips[i].timeline_start_ms; });
  for (std::size_t i = 1; i < order.size(); ++i) {
    const Clip& before = clips[order[i - 1]];
    if (end_ms(before) <= clips[order[i]].timeline_start_ms) continue;
    const std::string late = "clips." + std::to_string(order[i]);
    throw OperationError(op, "clips_overlap",
                         late + " starts at " + std::to_string(clips[order[i]].timeline_start_ms) +
                             " ms, but clips." + std::to_string(order[i - 1]) + " ends at " +
                             std::to_string(end_ms(before)) + " ms",
                         late + ".timeline_start_ms");
  }
}

CreatedIds place_clips(ProjectDocument& document, const PlaceClipsParams& p,
                       const EditContext& context) {
  const std::string op = "place_clips";
  std::optional<std::string> destination = p.track_id.value();
  CreatedIds created;
  if (p.new_track) {
    destination = insert_clip_track(document, op, p.new_track->value(), context);
    created.push_back(*destination);
  }
  Track& track = clip_track_for(document, op, destination);
  check_unlocked(op, track);

  std::vector<Clip> placed;
  for (const PlacedClip& wanted : raw(p.clips)) {
    const std::string path = "clips." + std::to_string(placed.size()) + ".";
    Clip clip = new_clip(
        document, op, track,
        {wanted.asset_id.value(), wanted.source_in_ms.value(), wanted.source_out_ms.value()},
        context, path);
    clip.timeline_start_ms = wanted.timeline_start_ms.value();
    check_not_negative(op, clip.timeline_start_ms, path + "timeline_start_ms");
    clip.id = context.new_id();
    check_overlap(op, track, clip, path + "timeline_start_ms");
    created.push_back(clip.id);
    placed.push_back(std::move(clip));
  }
  check_apart(op, placed);
  auto& clips = *clips_of(track);
  std::ranges::move(placed, std::back_inserter(clips));
  return created;
}

}  // namespace

OperationSpec place_clips_spec() {
  return edit_spec<PlaceClipsParams>(
      "place_clips",
      "Place up to 200 clips on one track in one step, each at an exact time, for example with "
      "every cut on a beat. Nothing that is already there moves: it fails if a clip would overlap "
      "another one. Returns the new clips' ids in the given order. "
      "A picture can be shown for any length: source_in_ms 0 and source_out_ms 20000 show it for "
      "20 seconds.",
      place_clips);
}

}  // namespace editor
