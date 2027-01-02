#include <map>

#include "document/masks.hpp"
#include "document/processing.hpp"
#include "document/properties.hpp"
#include "operations/specs.hpp"
#include "operations/support/common.hpp"
#include "operations/support/make_spec.hpp"
#include "operations/support/person_mask.hpp"
#include "operations/support/placement.hpp"
#include "operations/support/processing_common.hpp"

namespace editor {
namespace {

using rfl::DefaultVal;
using rfl::Description;

struct ReplaceClipParams {
  Description<"Id of the clip.", std::string> clip_id;
  Description<"Id of the asset to show instead.", std::string> asset_id;
  DefaultVal<Description<"Where to start within the new asset (ms).", Ms>> source_in_ms;
};

/// Shows a still from `in` on. A still has no speed, so the clip keeps its length on the timeline
/// and each keyframe its place there.
void show_still(Clip& clip, Ms in) {
  const Ms speed = speed_percent(clip);
  const Ms length = duration_ms(clip);
  const auto moved = [&](Ms at) {
    const Ms from_in = (at - clip.source_in_ms) * 100;
    return in + (from_in < 0 ? -divide(-from_in, speed) : divide(from_in, speed));
  };
  if (std::optional<std::vector<Animation>> animations = clip.animations.value()) {
    for (Animation& animation : *animations) {
      std::map<Ms, Keyframe> kept;  // of two that meet, the later one
      for (Keyframe keyframe : animation.keyframes) {
        keyframe.at_ms = moved(keyframe.at_ms);
        kept.insert_or_assign(keyframe.at_ms, keyframe);
      }
      animation.keyframes.clear();
      for (const auto& [at, keyframe] : kept) animation.keyframes.push_back(keyframe);
    }
    clip.animations = std::move(animations);
  }
  clip.retime = std::optional<Retime>();
  clip.source_in_ms = in;
  clip.source_out_ms = in + length;
}

/// What the new file can't have goes.
void fit_processing(const Track& track, Clip& clip, const AssetInfo& asset) {
  const Processing had = clip.processing.value().value_or(Processing());
  set_processing(clip, fitting_processing(had, had, track, asset, false));
}

CreatedIds replace_clip(ProjectDocument& document, const ReplaceClipParams& p,
                        const EditContext& context) {
  const std::string op = "replace_clip";
  auto [track, clip] = find_clip(document, op, p.clip_id.value());
  check_unlocked(op, track);
  check_no_time_map(op, clip, "clip_id");
  const AssetInfo& asset = usable_asset(op, track, p.asset_id.value(), context);
  const Ms in = raw(p.source_in_ms);
  if (asset.id == clip.asset_id && in == clip.source_in_ms) {
    throw OperationError(op, "nothing_to_change", "the clip shows exactly this already");
  }
  if (asset.id != clip.asset_id) {
    forget_clip_mask_times(clip, clip.source_in_ms);
    forget_effect_mask_times(clip, clip.source_in_ms);
  }
  if (asset.is_still) {
    fit_processing(track, clip, asset);
    check_source_range(op, asset, in, in + duration_ms(clip), "source_in_ms");
    show_still(clip, in);
    clip.asset_id = asset.id;
    check_person(op, "asset_id", clip, context);
    return {};
  }
  const Ms length = clip.source_out_ms - clip.source_in_ms;
  if (in < 0 || in + length > asset.duration_ms) {
    throw OperationError(op, "source_range_invalid",
                         "the clip needs " + std::to_string(length) + " ms of the file, which is " +
                             std::to_string(asset.duration_ms) +
                             " ms long; use a smaller source_in_ms, or make the clip shorter with "
                             "trim_clip first",
                         "source_in_ms");
  }
  shift_keyframes(clip, in - clip.source_in_ms);
  clip.asset_id = asset.id;
  clip.source_in_ms = in;
  clip.source_out_ms = in + length;
  fit_processing(track, clip, asset);
  return {};
}

}  // namespace

OperationSpec replace_clip_spec() {
  return edit_spec<ReplaceClipParams>(
      "replace_clip",
      "Show another file in a clip. It keeps its id, place, length, properties, effects and "
      "animations.",
      replace_clip);
}

}  // namespace editor
