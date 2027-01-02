// What `set_effects` and `set_sound_effects` share: checking the given effects against the table
// of their types, and changing the lists of clips. `Setting` is a row of `effect_settings()` or
// `sound_effect_settings()`.
#pragma once

#include <algorithm>
#include <array>
#include <optional>
#include <string>
#include <vector>

#include "document/effects.hpp"
#include "document/generic.hpp"
#include "operations/support/common.hpp"

namespace editor {

/// "amount_percent and size_percent"
template <class Kind, class Setting, std::size_t N>
std::string names_of_settings(const Kind& kind, const std::array<Setting, N>& settings) {
  std::string names;
  for (const Setting& setting : settings) {
    if (kind.*setting.range) names += (names.empty() ? "" : " and ") + setting.name;
  }
  return names;
}

template <class Effect, class Setting, std::size_t N>
void check_settings(const std::string& op, const std::vector<Effect>& effects,
                    const std::array<Setting, N>& settings) {
  const auto each = [&](const auto& check) {
    for (std::size_t i = 0; i < effects.size(); ++i) {
      for (const Setting& setting : settings) {
        const std::optional<int> value = setting.given(effects[i]);
        const std::string field = "effects." + std::to_string(i) + "." + setting.name;
        if (value) check(kind_of(effects[i]), setting, *value, field);
      }
    }
  };
  each([&](const auto& kind, const Setting& setting, int, const std::string& field) {
    if (kind.*setting.range) return;
    const std::string names = names_of_settings(kind, settings);
    throw OperationError(op, "setting_not_available",
                         kind.type + " has no " + setting.name + "; it has " +
                             (names.empty() ? "no settings" : names),
                         field);
  });
  each([&](const auto& kind, const Setting& setting, int value, const std::string& field) {
    const SettingRange& range = *(kind.*setting.range);
    if (value >= range.least && value <= range.most) return;
    throw OperationError(op, "value_out_of_range",
                         setting.name + " of " + kind.type + " must be from " +
                             std::to_string(range.least) + " to " + std::to_string(range.most),
                         field);
  });
}

/// The list after `mode` "add", "replace" or "remove" with the given effects.
template <class Effect>
std::vector<Effect> changed_effects(std::vector<Effect> effects, const std::vector<Effect>& given,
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

/// Changes the list `field` of every clip. `effects_of` reads it.
template <class Effect, class Field, class EffectsOf>
void change_effects(const std::string& op, const std::vector<Target>& targets,
                    const std::vector<Effect>& given, const std::string& mode, std::size_t most,
                    Field Clip::* field, const EffectsOf& effects_of) {
  bool any_change = false;
  for (const Target& target : targets) {
    std::vector<Effect> effects = changed_effects(effects_of(*target.clip), given, mode);
    if (effects.size() > most) {
      throw OperationError(op, "too_many_effects",
                           "a clip can have at most " + std::to_string(most) + " effects; clip " +
                               target.clip->id + " would have " + std::to_string(effects.size()),
                           "effects");
    }
    const Field wanted =
        effects.empty() ? std::optional<std::vector<Effect>>() : std::optional(std::move(effects));
    any_change = any_change || !same_effects(target.clip->*field, wanted);
    target.clip->*field = wanted;
  }
  if (!any_change) {
    throw OperationError(op, "nothing_to_change", "these clips have exactly these effects already",
                         "effects");
  }
}

/// One line for each type with its settings, for the description of the tool. Limits are left out
/// where `is_usual` says that the description has given them already.
template <class Kind, class Setting, std::size_t N, class IsUsual>
std::string describe_kinds(const std::vector<Kind>& kinds, const std::array<Setting, N>& settings,
                           const IsUsual& is_usual) {
  std::string text;
  for (const Kind& kind : kinds) {
    text += (text.empty() ? "" : "\n") + kind.type + ": " + kind.about + ".";
    for (const Setting& setting : settings) {
      const std::optional<SettingRange>& range = kind.*setting.range;
      if (!range) continue;
      text += " " + setting.name;
      if (!is_usual(*range)) {
        text += " " + std::to_string(range->least) + " to " + std::to_string(range->most);
      }
      text += " (" + std::to_string(range->preset) + ")";
    }
  }
  return text;
}

}  // namespace editor
