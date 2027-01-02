// Files made from the originals: calmer, cleaner or smoother pictures, or only the voice
// (plan 29 §4.8). The document only says what is wanted; the app makes the files.
#include "document/generic.hpp"
#include "document/processing.hpp"
#include "operations/specs.hpp"
#include "operations/support/common.hpp"
#include "operations/support/make_spec.hpp"
#include "operations/support/processing_common.hpp"
#include "operations/support/steady.hpp"

namespace editor {
namespace {

using rfl::Description;

constexpr const char* kOp = "set_processing";

struct SetProcessingParams {
  using Ids = rfl::Validator<std::vector<std::string>,
                             rfl::Size<rfl::AllOf<rfl::Minimum<1>, rfl::Maximum<500>>>>;
  using Percent = std::optional<IntBetween<0, 100>>;
  Description<"Ids of the clips; all get the same values.", Ids> clip_ids =
      Ids(std::vector<std::string>(1));
  Description<
      "Calms shaky footage. Usually 50; cuts off a ninth of the width and height, at 100 a "
      "fifth.",
      Percent>
      stabilise_percent;
  Description<"Takes noise (grain) out of the picture. Usually 50.", Percent> picture_noise_percent;
  Description<"For old interlaced footage with combed edges.", std::optional<bool>> deinterlace;
  Description<"Makes pictures in between, for a speed below 100.", std::optional<bool>>
      smooth_motion;
  Description<
      "Leaves only the voice in the sound: 100 for heavy noise, wind or music behind "
      "speech.",
      Percent>
      isolate_voice_percent;
};

/// Sets what is given; 0 and false take it away.
void apply(const SetProcessingParams::Percent& given, auto& field) {
  if (!given) return;
  const int value = given->value();
  field =
      value == 0 ? std::optional<IntBetween<1, 100>>() : std::optional(IntBetween<1, 100>(value));
}
void apply(const std::optional<bool>& given, auto& field) {
  if (given) field = *given ? std::optional(true) : std::optional<bool>();
}

/// The first field for pictures that is switched on.
std::optional<std::string> picture_field(const SetProcessingParams& p) {
  const auto on = [](const auto& field) { return field.value() && raw(*field.value()) != 0; };
  if (on(p.stabilise_percent)) return "stabilise_percent";
  if (on(p.picture_noise_percent)) return "picture_noise_percent";
  if (p.deinterlace.value().value_or(false)) return "deinterlace";
  if (p.smooth_motion.value().value_or(false)) return "smooth_motion";
  return std::nullopt;
}

/// Taking away is always possible.
void check_kind(const Target& target, const SetProcessingParams& p, const EditContext& context) {
  const AssetInfo* asset = find_asset(context.assets, target.clip->asset_id);
  if (!asset) return;  // the invariants say so
  if (const auto field = picture_field(p);
      field && !takes_picture_processing(*target.track, *asset)) {
    throw OperationError(kOp, "property_not_applicable",
                         *field + " is for videos on video tracks; clip " + target.clip->id +
                             (asset->is_still ? " shows a picture" : " is on an audio track"),
                         field);
  }
  const auto& voice = p.isolate_voice_percent.value();
  if (voice && voice->value() > 0 && !asset->has_audio) {
    throw OperationError(kOp, "property_not_applicable",
                         "the file of clip " + target.clip->id + " has no sound",
                         "isolate_voice_percent");
  }
}

CreatedIds run(ProjectDocument& document, const SetProcessingParams& p,
               const EditContext& context) {
  const std::vector<Target> targets = find_clips(document, kOp, raw(p.clip_ids));
  for (const Target& target : targets) check_kind(target, p, context);
  const bool smooth = p.smooth_motion.value().value_or(false);
  bool changed = false;
  for (const Target& target : targets) {
    Clip& clip = *target.clip;
    if (smooth && !context.can_smooth_motion && !has_smooth_motion(clip)) {
      throw OperationError(kOp, "not_on_this_mac", "smooth_motion needs macOS 15.4 or later",
                           "smooth_motion");
    }
    const Processing had = clip.processing.value().value_or(Processing());
    Processing wanted = had;
    apply(p.stabilise_percent.value(), wanted.stabilise_percent);
    apply(p.picture_noise_percent.value(), wanted.picture_noise_percent);
    apply(p.deinterlace.value(), wanted.deinterlace);
    apply(p.smooth_motion.value(), wanted.smooth_motion);
    apply(p.isolate_voice_percent.value(), wanted.isolate_voice_percent);
    if (rfl::json::write(wanted) == rfl::json::write(had)) continue;
    set_processing(clip, std::move(wanted));
    changed = true;
  }
  if (!changed) {
    throw OperationError(kOp, "nothing_to_change",
                         "give at least one field that differs from what the clips have");
  }
  check_steady(kOp, "stabilise_percent", targets);
  return {};
}

}  // namespace

OperationSpec set_processing_spec() {
  return edit_spec<SetProcessingParams>(
      kOp,
      "Improve the footage of clips: calm a shaky picture, take out noise, isolate the voice, "
      "smooth slow motion. 0 or false takes one away; fields left out stay. The app makes the "
      "files in the background.",
      run);
}

}  // namespace editor
