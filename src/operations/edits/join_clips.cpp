// Makes one clip of clips that go on where the one before them ends, as after a split.
#include <algorithm>
#include <cstdlib>
#include <rfl/json.hpp>
#include <set>

#include "document/properties.hpp"
#include "document/transitions.hpp"
#include "operations/specs.hpp"
#include "operations/support/common.hpp"
#include "operations/support/make_spec.hpp"

namespace editor {
namespace {

using rfl::Description;

constexpr const char* kOp = "join_clips";

struct JoinClipsParams {
  using Ids = rfl::Validator<std::vector<std::string>,
                             rfl::Size<rfl::AllOf<rfl::Minimum<1>, rfl::Maximum<500>>>>;
  Description<"Ids of the clips; each is joined with the clip right before it.", Ids> clip_ids =
      Ids(std::vector<std::string>(1));
};

/// Everything that two joined clips must have in common, but for the file and the speed.
std::string content(Clip clip) {
  clip.id.clear();
  clip.timeline_start_ms = clip.source_in_ms = clip.source_out_ms = 0;
  clip.retime = std::optional<Retime>();
  clip.fade_in_ms = FadeIn{};
  clip.fade_out_ms = FadeOut{};
  clip.transition_in = std::optional<TransitionIn>();
  return rfl::json::write(clip);
}

/// Null if they can be joined.
const char* why_not(const Clip* before, const Clip& clip) {
  if (!before) return "no clip ends right before it";
  if (before->asset_id != clip.asset_id) return "they come from different files";
  if (speed_percent(*before) != speed_percent(clip)) return "they have different speeds";
  const Ms allowed = clip.retime.value() ? 1 : 0;  // of rounding
  if (std::abs(clip.source_in_ms - before->source_out_ms) > allowed) {
    return "the second one doesn't go on in the file where the first one ends";
  }
  if (content(*before) != content(clip)) return "their properties, effects or animations differ";
  return nullptr;
}

void append(Clip& joined, const Clip& next) {
  if (joined.retime.value()) {
    joined.retime = std::optional(
        Retime{SpeedPercent(speed_percent(joined)), duration_ms(joined) + duration_ms(next), {}});
  }
  joined.source_out_ms = next.source_out_ms;
  joined.fade_out_ms = next.fade_out_ms;
}

/// Each length was rounded, so their sum can be too far from the source range.
void fit_source(Clip& clip, Ms file_ms) {
  if (!clip.retime.value()) return;
  const int speed = speed_percent(clip);
  const Ms length = duration_ms(clip);
  const Ms off = length * speed - (clip.source_out_ms - clip.source_in_ms) * 100;
  if (std::abs(off) <= 100 + speed) return;
  const Ms out = clip.source_in_ms + divide(length * speed, 100);
  if (out <= file_ms) {
    clip.source_out_ms = out;
  } else {
    set_source_range(clip, clip.source_in_ms, file_ms);
  }
}

CreatedIds join_clips(ProjectDocument& document, const JoinClipsParams& p,
                      const EditContext& context) {
  const Ms min_ms = min_duration_ms(document);
  std::set<std::string> joining;
  for (const Target& target : find_clips(document, kOp, raw(p.clip_ids))) {
    const std::vector<Clip>& clips = *clips_of(*target.track);
    const Clip* before =
        clip_before(clips, static_cast<std::size_t>(target.clip - clips.data()), min_ms);
    check_no_time_map(kOp, *target.clip, target.field);
    if (before) check_no_time_map(kOp, *before, target.field);
    if (const char* reason = why_not(before, *target.clip)) {
      throw OperationError(
          kOp, "cannot_join",
          "clip " + target.clip->id + " can't be joined with the one before it: " + reason,
          target.field);
    }
    joining.insert(target.clip->id);
  }
  for (Track& track : document.tracks) {
    std::vector<Clip>* clips = clips_of(track);
    if (!clips) continue;
    std::vector<Clip> kept;
    std::set<std::string> changed;
    for (const Clip& clip : *clips) {
      if (joining.contains(clip.id)) {
        append(kept.back(), clip);
        changed.insert(kept.back().id);
      } else {
        kept.push_back(clip);
      }
    }
    for (Clip& clip : kept) {
      if (!changed.contains(clip.id)) continue;
      fit_source(clip, find_asset(context.assets, clip.asset_id)->duration_ms);
    }
    *clips = std::move(kept);
  }
  return {};
}

}  // namespace

OperationSpec join_clips_spec() {
  return edit_spec<JoinClipsParams>(
      kOp,
      "Make one clip again of clips that were split: each given clip is joined with the one right "
      "before it. They must show one stretch of the same file and have the same properties.",
      join_clips);
}

}  // namespace editor
