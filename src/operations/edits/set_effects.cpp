// What is done to clips' pictures beyond the look: a list of effects (plan 21 §4.4). Which there
// are, with their settings, comes from document/effects.hpp.
#include "document/effects.hpp"
#include "operations/specs.hpp"
#include "operations/support/common.hpp"
#include "operations/support/effect_list.hpp"
#include "operations/support/make_spec.hpp"

namespace editor {
namespace {

using rfl::DefaultVal;
using rfl::Description;

constexpr const char* kOp = "set_effects";

struct SetEffectsParams {
  using Ids = rfl::Validator<std::vector<std::string>,
                             rfl::Size<rfl::AllOf<rfl::Minimum<1>, rfl::Maximum<500>>>>;
  Description<"Ids of the clips; all get the same change. Video tracks only.", Ids> clip_ids =
      Ids(std::vector<std::string>(1));
  Description<"The effects, in the order in which they are applied.",
              rfl::Validator<std::vector<Effect>, rfl::Size<rfl::Maximum<kMaxEffects>>>>
      effects;
  using Mode = Description<
      "add: an effect that the clip has already gets these settings as a whole, others go to the "
      "end. replace: these are all effects of the clips; an empty list removes all. remove: takes "
      "away the effects of these types.",
      rfl::Literal<"add", "replace", "remove">>;
  DefaultVal<Mode> mode = Mode(rfl::Literal<"add", "replace", "remove">::make<"add">());
};

CreatedIds set_effects(ProjectDocument& document, const SetEffectsParams& p, const EditContext&) {
  const std::vector<Effect>& given = raw(p.effects);
  const std::string mode = p.mode.value().value().name();
  if (mode != "remove") check_settings(kOp, given, effect_settings());
  const std::vector<Target> targets = find_clips(document, kOp, raw(p.clip_ids));
  for (const Target& target : targets) {
    if (!is_audio(*target.track)) continue;
    throw OperationError(
        kOp, "property_not_applicable",
        "effects are for clips on video tracks; clip " + target.clip->id + " is on an audio track",
        target.field);
  }
  change_effects(kOp, targets, given, mode, kMaxEffects, &Clip::effects, effects_of);
  return {};
}

/// Made from the table, so that it can't get out of date.
std::string description() {
  return "Add, change, reorder or remove effects of clips: things done to the whole picture for "
         "the whole clip, one after another, at most 8. Settings that are left out get their usual "
         "value, given in brackets below; they go from 0 to 100, or to 360 for degrees, unless it "
         "says otherwise. To have one type twice, or to change the order, use mode replace.\n" +
         describe_kinds(effect_kinds(), effect_settings(), [](const SettingRange& range) {
           return range.least == 0 && (range.most == 100 || range.most == 360);
         });
}

}  // namespace

OperationSpec set_effects_spec() {
  return edit_spec<SetEffectsParams>(kOp, description(), set_effects);
}

}  // namespace editor
