// What is done to clips' sound: a list of effects, as `set_effects` for the picture (plan 25 §4.4).
// Which there are, with their settings, comes from document/sound_effects.hpp.
#include "document/sound_effects.hpp"
#include "operations/specs.hpp"
#include "operations/support/common.hpp"
#include "operations/support/effect_list.hpp"
#include "operations/support/make_spec.hpp"

namespace editor {
namespace {

using rfl::DefaultVal;
using rfl::Description;

constexpr const char* kOp = "set_sound_effects";

struct SetSoundEffectsParams {
  using Ids = rfl::Validator<std::vector<std::string>,
                             rfl::Size<rfl::AllOf<rfl::Minimum<1>, rfl::Maximum<500>>>>;
  Description<"Ids of the clips; all get the same change.", Ids> clip_ids =
      Ids(std::vector<std::string>(1));
  Description<"The effects, in the order in which they are applied.",
              rfl::Validator<std::vector<SoundEffect>, rfl::Size<rfl::Maximum<kMaxSoundEffects>>>>
      effects;
  using Mode = Description<
      "add: an effect that the clip has already gets these settings as a whole, others go to the "
      "end. replace: these are all effects of the clips; an empty list removes all. remove: takes "
      "away the effects of these types.",
      rfl::Literal<"add", "replace", "remove">>;
  DefaultVal<Mode> mode = Mode(rfl::Literal<"add", "replace", "remove">::make<"add">());
};

CreatedIds set_sound_effects(ProjectDocument& document, const SetSoundEffectsParams& p,
                             const EditContext& context) {
  const std::vector<SoundEffect>& given = raw(p.effects);
  const std::string mode = p.mode.value().value().name();
  if (mode != "remove") check_settings(kOp, given, sound_effect_settings());
  const std::vector<Target> targets = find_clips(document, kOp, raw(p.clip_ids));
  for (const Target& target : targets) {
    const AssetInfo* asset = find_asset(context.assets, target.clip->asset_id);
    if (asset && asset->has_audio) continue;
    throw OperationError(kOp, "no_sound", "the file of clip " + target.clip->id + " has no sound",
                         target.field);
  }
  store_effects(
      kOp, targets, kMaxSoundEffects, &Clip::sound_effects,
      [&](const Clip& clip) { return changed_effects(sound_effects_of(clip), given, mode); },
      "these clips have exactly these effects already");
  return {};
}

/// Made from the table, so that it can't get out of date.
std::string description() {
  return "Add, change, reorder or remove effects of clips' sound, for the whole clip, one after "
         "another, at most 8. Settings that are left out get their usual value, given in brackets "
         "below; amount_percent goes from 0 to 100 unless it says otherwise.\n" +
         describe_kinds(
             sound_effect_kinds(), sound_effect_settings(),
             [](const SettingRange& range) { return range.least == 0 && range.most == 100; });
}

}  // namespace

OperationSpec set_sound_effects_spec() {
  return edit_spec<SetSoundEffectsParams>(kOp, description(), set_sound_effects);
}

}  // namespace editor
