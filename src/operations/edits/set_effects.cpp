// What is done to clips' pictures beyond the look: a list of effects (plan 21 §4.4). Which there
// are, with their settings, comes from document/effects.hpp.
#include <algorithm>

#include "document/effects.hpp"
#include "operations/specs.hpp"
#include "operations/support/common.hpp"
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

/// "amount_percent and size_percent"
std::string settings_of(const EffectKind& kind) {
  std::string names;
  for (const EffectSetting& setting : effect_settings()) {
    if (kind.*setting.range) names += (names.empty() ? "" : " and ") + setting.name;
  }
  return names;
}

void check_settings(const std::vector<Effect>& effects) {
  const auto each = [&](const auto& check) {
    for (std::size_t i = 0; i < effects.size(); ++i) {
      for (const EffectSetting& setting : effect_settings()) {
        const std::optional<int> value = setting.given(effects[i]);
        const std::string field = "effects." + std::to_string(i) + "." + setting.name;
        if (value) check(kind_of(effects[i]), setting, *value, field);
      }
    }
  };
  each([](const EffectKind& kind, const EffectSetting& setting, int, const std::string& field) {
    if (kind.*setting.range) return;
    throw OperationError(kOp, "setting_not_available",
                         kind.type + " has no " + setting.name + "; it has " + settings_of(kind),
                         field);
  });
  each([](const EffectKind& kind, const EffectSetting& setting, int value,
          const std::string& field) {
    const SettingRange& range = *(kind.*setting.range);
    if (value >= range.least && value <= range.most) return;
    throw OperationError(kOp, "value_out_of_range",
                         setting.name + " of " + kind.type + " must be from " +
                             std::to_string(range.least) + " to " + std::to_string(range.most),
                         field);
  });
}

std::vector<Effect> changed(std::vector<Effect> effects, const std::vector<Effect>& given,
                            const std::string& mode) {
  if (mode == "replace") effects.clear();
  for (const Effect& effect : given) {
    const auto same = [&](const Effect& other) {
      return other.type.value() == effect.type.value();
    };
    if (mode == "remove") {
      std::erase_if(effects, same);
      continue;
    }
    const auto there = mode == "add" ? std::ranges::find_if(effects, same) : effects.end();
    if (there == effects.end()) {
      effects.push_back(normal(effect));
    } else {
      *there = normal(effect);
    }
  }
  return effects;
}

CreatedIds set_effects(ProjectDocument& document, const SetEffectsParams& p, const EditContext&) {
  const std::vector<Effect>& given = raw(p.effects);
  const std::string mode = p.mode.value().value().name();
  if (mode != "remove") check_settings(given);
  const std::vector<Target> targets = find_clips(document, kOp, raw(p.clip_ids));
  for (const Target& target : targets) {
    if (!is_audio(*target.track)) continue;
    throw OperationError(
        kOp, "property_not_applicable",
        "effects are for clips on video tracks; clip " + target.clip->id + " is on an audio track",
        target.field);
  }
  bool any_change = false;
  for (const Target& target : targets) {
    std::vector<Effect> effects = changed(effects_of(*target.clip), given, mode);
    if (effects.size() > kMaxEffects) {
      throw OperationError(kOp, "too_many_effects",
                           "a clip can have at most " + std::to_string(kMaxEffects) +
                               " effects; clip " + target.clip->id + " would have " +
                               std::to_string(effects.size()),
                           "effects");
    }
    const EffectsField field =
        effects.empty() ? std::optional<std::vector<Effect>>() : std::optional(std::move(effects));
    any_change = any_change || !same_effects(target.clip->effects, field);
    target.clip->effects = field;
  }
  if (!any_change) {
    throw OperationError(kOp, "nothing_to_change", "these clips have exactly these effects already",
                         "effects");
  }
  return {};
}

/// Made from the table, so that it can't get out of date.
std::string description() {
  std::string text =
      "Add, change, reorder or remove effects of clips: things done to the whole picture for the "
      "whole clip, one after another, at most 8. Settings that are left out get their usual value, "
      "given in brackets below; they go from 0 to 100, or to 360 for degrees, unless it says "
      "otherwise. To have one type twice, or to change the order, use mode "
      "replace.\n";
  for (const EffectKind& kind : effect_kinds()) {
    text += kind.type + ": " + kind.about + ".";
    for (const EffectSetting& setting : effect_settings()) {
      const std::optional<SettingRange>& range = kind.*setting.range;
      if (!range) continue;
      text += " " + setting.name;
      const bool usual = range->least == 0 && (range->most == 100 || range->most == 360);
      if (!usual) text += " " + std::to_string(range->least) + " to " + std::to_string(range->most);
      text += " (" + std::to_string(range->preset) + ")";
    }
    text += "\n";
  }
  text.pop_back();
  return text;
}

}  // namespace

OperationSpec set_effects_spec() {
  return edit_spec<SetEffectsParams>(kOp, description(), set_effects);
}

}  // namespace editor
