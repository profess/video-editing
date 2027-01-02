// The effects a clip can have: one row for each type, read by the operation, the invariants, the
// agent's description, the window and the drawing.
#pragma once

#include <array>
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

#include "document/animation.hpp"
#include "document/document.hpp"

namespace editor {

struct SettingRange {
  int least = 0;
  int most = 0;
  /// The usual value. It must not change once released: documents don't store it.
  int preset = 0;
};

struct EffectKind {
  std::string type;
  /// In the window.
  std::string label;
  /// For the agent.
  std::string about;
  /// The case in effect.frag. Never used again for another effect.
  int code = 0;
  int passes = 1;
  /// Makes parts of the picture transparent, so what is below can be seen.
  bool transparent = false;
  std::optional<SettingRange> amount = {};
  std::optional<SettingRange> size = {};
  std::optional<SettingRange> angle = {};
  std::optional<SettingRange> hue = {};
};

const std::vector<EffectKind>& effect_kinds();
const EffectKind& kind_of(const Effect& effect);

/// Usual values are filled in; 0 for settings that the type doesn't have.
struct EffectValues {
  double amount = 0;
  double size = 0;
  double angle = 0;
  double hue = 0;
  bool operator==(const EffectValues&) const = default;
};
/// At a time of the source, with decimals: an amount that changes slowly would move in steps.
EffectValues values_of(const Effect& effect, double source_ms);

/// Empty if the amount doesn't change.
const std::vector<Keyframe>& amount_keyframes(const Effect& effect);
bool is_amount_animated(const Effect& effect);
/// Without keyframes the amount is constant again, at its usual value.
void set_amount_keyframes(Effect& effect, std::vector<Keyframe> keyframes);
/// Of the type's amount, which it must have.
Limits amount_limits(const EffectKind& kind);

/// One of the four settings, for code that goes through all of them.
struct EffectSetting {
  /// As in the document.
  std::string name;
  std::string label;
  std::string unit;
  std::optional<SettingRange> EffectKind::* range;
  double EffectValues::* value;
  /// What the effect holds itself, without the usual value.
  std::optional<int> (*given)(const Effect& effect);
};
const std::array<EffectSetting, 4>& effect_settings();

bool is_enabled(const Effect& effect);
/// Absent instead of usual values, so that equal effects have equal JSON.
Effect normal(Effect effect);
bool same_effects(const EffectsField& a, const EffectsField& b);

/// Switched off, or an amount of 0 at this time if the type has an amount.
bool does_nothing(const Effect& effect, double source_ms);
/// Empty if the clip has none.
const std::vector<Effect>& effects_of(const Clip& clip);

inline constexpr std::size_t kMaxEffects = 8;

}  // namespace editor
