// The sound effects a clip can have: one row for each type, read by the operation, the invariants,
// the agent's description and the window. What each does to the sound is in
// engine/sound/sound_chain.cpp.
#pragma once

#include <array>
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

#include "document/effects.hpp"

namespace editor {

struct SoundEffectKind {
  std::string type;
  /// In the window.
  std::string label;
  /// For the agent.
  std::string about;
  std::optional<SettingRange> amount = {};
  std::optional<SettingRange> frequency = {};
  std::optional<SettingRange> time = {};
  std::optional<SettingRange> semitones = {};
};

const std::vector<SoundEffectKind>& sound_effect_kinds();
const SoundEffectKind& kind_of(const SoundEffect& effect);

/// Usual values are filled in; 0 for settings that the type doesn't have.
struct SoundEffectValues {
  int amount = 0;
  int frequency = 0;
  int time = 0;
  int semitones = 0;
  bool operator==(const SoundEffectValues&) const = default;
};
SoundEffectValues values_of(const SoundEffect& effect);

/// As `EffectSetting`.
struct SoundEffectSetting {
  std::string name;
  std::string label;
  std::string unit;
  std::optional<SettingRange> SoundEffectKind::* range;
  int SoundEffectValues::* value;
  std::optional<int> (*given)(const SoundEffect& effect);
};
const std::array<SoundEffectSetting, 4>& sound_effect_settings();

bool is_enabled(const SoundEffect& effect);
/// Absent instead of usual values, so that equal effects have equal JSON.
SoundEffect normal(SoundEffect effect);
bool same_effects(const SoundEffectsField& a, const SoundEffectsField& b);

/// Switched off, an amount of 0, or a pitch of 0.
bool does_nothing(const SoundEffect& effect);
/// Empty if the clip has none.
const std::vector<SoundEffect>& sound_effects_of(const Clip& clip);

inline constexpr std::size_t kMaxSoundEffects = 8;

}  // namespace editor
