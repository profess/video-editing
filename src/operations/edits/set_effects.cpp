// What is done to clips' pictures beyond the look: a list of effects (plan 21 §4.4). Which there
// are, with their settings, comes from document/effects.hpp.
#include <algorithm>
#include <set>
#include <utility>

#include "document/effects.hpp"
#include "document/masks.hpp"
#include "operations/specs.hpp"
#include "operations/support/common.hpp"
#include "operations/support/make_spec.hpp"

namespace editor {
namespace {

using rfl::DefaultVal;
using rfl::Description;

constexpr const char* kOp = "set_effects";

/// The fields of the document's `Effect` that this operation changes. Its mask belongs to
/// `set_mask`, the keyframes of its amount to `set_keyframes`.
struct EffectParams {
  EffectType type;
  EffectEnabled enabled;
  EffectAmount amount_percent;
  EffectSize size_percent;
  EffectAngle angle_degrees;
  EffectHue hue_degrees;
  Description<
      "For replace: the present place of this effect in the list, from 0. Then it keeps "
      "its mask and keyframes. Only for one clip.",
      std::optional<IntBetween<0, kMaxEffects - 1>>>
      was;
};

/// With nothing but the settings.
Effect effect_from(const EffectParams& given) {
  return normal({.type = given.type,
                 .enabled = given.enabled,
                 .amount_percent = given.amount_percent,
                 .size_percent = given.size_percent,
                 .angle_degrees = given.angle_degrees,
                 .hue_degrees = given.hue_degrees});
}

struct SetEffectsParams {
  using Ids = rfl::Validator<std::vector<std::string>,
                             rfl::Size<rfl::AllOf<rfl::Minimum<1>, rfl::Maximum<500>>>>;
  Description<"Ids of the clips; all get the same change. Video tracks only.", Ids> clip_ids =
      Ids(std::vector<std::string>(1));
  Description<"The effects, in the order in which they are applied.",
              rfl::Validator<std::vector<EffectParams>, rfl::Size<rfl::Maximum<kMaxEffects>>>>
      effects;
  using Mode = Description<
      "add: an effect that the clip has already gets these settings as a whole and keeps its "
      "mask and keyframes, others go to the end. replace: these are all effects of the clips; an "
      "empty list "
      "removes all. remove: takes away the effects of these types.",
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

void check_settings(const std::vector<EffectParams>& given) {
  std::vector<Effect> effects;
  for (const EffectParams& one : given) effects.push_back(effect_from(one));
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

/// `was` names an effect that is there, of the same type, and none twice.
void check_places(const std::vector<EffectParams>& given, const std::string& mode,
                  const std::vector<Target>& targets) {
  std::set<int> named;
  for (std::size_t i = 0; i < given.size(); ++i) {
    const auto& was = given[i].was.value();
    if (!was) continue;
    const std::string field = "effects." + std::to_string(i) + ".was";
    const auto fail = [&](const std::string& message) {
      throw OperationError(kOp, "params_invalid", message, field);
    };
    if (mode != "replace") fail("was is only for mode replace");
    if (targets.size() != 1) fail("was is for one clip only");
    const std::vector<Effect>& effects = effects_of(*targets.front().clip);
    const auto place = static_cast<std::size_t>(was->value());
    if (place >= effects.size() || effects[place].type.value() != given[i].type.value()) {
      fail("the clip has no " + given[i].type.name() + " at " + std::to_string(place));
    }
    if (!named.insert(was->value()).second) fail("another effect has the same was");
  }
}

/// The new settings on what was there, which keeps everything that isn't a setting.
Effect with_settings(const Effect& before, const std::vector<EffectParams>& all,
                     const EffectParams& given) {
  Effect effect = effect_from(given);
  effect.mask = before.mask;
  if (is_amount_animated(before)) {
    if (given.amount_percent.value()) {
      throw OperationError(
          kOp, "amount_is_animated",
          "the amount of " + given.type.name() +
              " changes over time; leave it out, or remove its keyframes with set_keyframes first",
          "effects." + std::to_string(&given - all.data()) + ".amount_percent");
    }
    effect.amount_keyframes = before.amount_keyframes;
  }
  return effect;
}

/// Every entry takes over the mask and keyframes of an effect of its type: of the one that `was`
/// names, or else of the first that is left, those of `blur_faces` last.
std::vector<Effect> replaced(const std::vector<Effect>& before,
                             const std::vector<EffectParams>& given) {
  std::vector<const Effect*> left;
  for (const Effect& effect : before) left.push_back(&effect);
  for (const EffectParams& entry : given) {
    if (const auto& was = entry.was.value()) left[static_cast<std::size_t>(was->value())] = nullptr;
  }
  const auto take = [&](const EffectParams& entry) -> const Effect* {
    if (const auto& was = entry.was.value()) return &before[static_cast<std::size_t>(was->value())];
    for (const bool searched : {false, true}) {
      const auto found = std::ranges::find_if(left, [&](const Effect* effect) {
        return effect && effect->type.value() == entry.type.value() &&
               is_searched(*effect) == searched;
      });
      if (found != left.end()) return std::exchange(*found, nullptr);
    }
    return nullptr;
  };
  std::vector<Effect> effects;
  for (const EffectParams& entry : given) {
    const Effect* from = take(entry);
    effects.push_back(from ? with_settings(*from, given, entry) : effect_from(entry));
  }
  return effects;
}

/// An effect of `blur_faces` is never what add and remove mean: the faces would be seen.
std::vector<Effect> changed(std::vector<Effect> effects, const std::vector<EffectParams>& given,
                            const std::string& mode) {
  if (mode == "replace") return replaced(effects, given);
  for (const EffectParams& entry : given) {
    const auto same = [&](const Effect& other) {
      return other.type.value() == entry.type.value() && !is_searched(other);
    };
    if (mode == "remove") {
      std::erase_if(effects, same);
      continue;
    }
    const auto there = std::ranges::find_if(effects, same);
    if (there == effects.end()) {
      effects.push_back(effect_from(entry));
    } else {
      *there = with_settings(*there, given, entry);
    }
  }
  return effects;
}

/// Whether a clip has such an effect of `blur_faces`, which remove leaves alone.
bool keeps_faces_blurred(const std::vector<Target>& targets,
                         const std::vector<EffectParams>& given) {
  return std::ranges::any_of(targets, [&](const Target& target) {
    return std::ranges::any_of(effects_of(*target.clip), [&](const Effect& effect) {
      return is_searched(effect) && std::ranges::any_of(given, [&](const EffectParams& entry) {
               return entry.type.value() == effect.type.value();
             });
    });
  });
}

CreatedIds set_effects(ProjectDocument& document, const SetEffectsParams& p, const EditContext&) {
  const std::vector<EffectParams>& given = raw(p.effects);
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
  check_places(given, mode, targets);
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
    throw OperationError(kOp, "nothing_to_change",
                         mode == "remove" && keeps_faces_blurred(targets, given)
                             ? "the blur on faces stays; blur_faces with remove takes it away"
                             : "these clips have exactly these effects already",
                         "effects");
  }
  return {};
}

/// Made from the table, so that it can't get out of date.
std::string description() {
  std::string text =
      "Add, change, reorder or remove effects of clips: things done to the whole picture for the "
      "whole clip, unless set_mask or set_keyframes limits them, one after another, at most 8. "
      "Settings that are "
      "left out get their usual value, "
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
