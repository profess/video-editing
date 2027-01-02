#include "document/effects.hpp"

#include <algorithm>
#include <utility>

#include "document/generic.hpp"
#include "document/masks.hpp"

namespace editor {
namespace {

template <auto Field>
std::optional<int> given(const Effect& effect) {
  const auto& value = (effect.*Field).value();
  return value ? std::optional<int>(raw(*value)) : std::nullopt;
}

}  // namespace

// What each one does exactly is in plans/completed/21-effect-list.md §4.1 and in effect.frag.
const std::vector<EffectKind>& effect_kinds() {
  static const std::vector<EffectKind> kinds = {
      {.type = "exposure",
       .label = "Exposure",
       .about = "brighter or darker, like a camera's exposure",
       .code = 1,
       .amount = {{-100, 100, 30}}},
      {.type = "tint",
       .label = "Tint",
       .about = "towards magenta above 0, green below",
       .code = 2,
       .amount = {{-100, 100, 20}}},
      {.type = "highlights",
       .label = "Highlights",
       .about = "only the bright parts brighter or darker",
       .code = 3,
       .amount = {{-100, 100, -30}}},
      {.type = "shadows",
       .label = "Shadows",
       .about = "only the dark parts brighter or darker",
       .code = 4,
       .amount = {{-100, 100, 30}}},
      {.type = "vibrance",
       .label = "Vibrance",
       .about = "stronger colours, pale ones most",
       .code = 5,
       .amount = {{-100, 100, 40}}},
      {.type = "fade",
       .label = "Faded film",
       .about = "pale blacks, like old film",
       .code = 6,
       .amount = {{0, 100, 40}}},
      {.type = "colorize",
       .label = "One colour",
       .about = "the whole picture in one colour; hue 35 is sepia",
       .code = 7,
       .amount = {{0, 100, 100}},
       .hue = {{0, 360, 35}}},
      {.type = "split_tone",
       .label = "Split tone",
       .about = "this hue in bright parts, its opposite in dark ones; 30 is orange and teal",
       .code = 8,
       .amount = {{0, 100, 40}},
       .hue = {{0, 360, 30}}},
      {.type = "keep_color",
       .label = "Keep one colour",
       .about = "black and white except for colours near this hue; size is how near",
       .code = 9,
       .amount = {{0, 100, 100}},
       .size = {{1, 100, 20}},
       .hue = {{0, 360, 0}}},
      {.type = "invert",
       .label = "Invert",
       .about = "a negative",
       .code = 10,
       .amount = {{0, 100, 100}}},
      {.type = "posterize",
       .label = "Posterise",
       .about = "only a few steps of each colour",
       .code = 11,
       .amount = {{0, 100, 80}}},
      {.type = "blur",
       .label = "Blur",
       .about = "softens the picture",
       .code = 12,
       .passes = 2,
       .amount = {{0, 100, 30}}},
      {.type = "motion_blur",
       .label = "Motion blur",
       .about = "smears along the angle",
       .code = 13,
       .amount = {{0, 100, 30}},
       .angle = {{0, 360, 0}}},
      {.type = "zoom_blur",
       .label = "Zoom blur",
       .about = "smears towards the middle",
       .code = 14,
       .amount = {{0, 100, 30}}},
      {.type = "sharpen",
       .label = "Sharpen",
       .about = "crisper details",
       .code = 15,
       .amount = {{0, 100, 40}}},
      {.type = "glow",
       .label = "Glow",
       .about = "bright parts shine; size is how far",
       .code = 16,
       .passes = 3,
       .amount = {{0, 100, 40}},
       .size = {{1, 100, 30}}},
      {.type = "vignette",
       .label = "Vignette",
       .about = "dark corners; size is how far they reach in",
       .code = 17,
       .amount = {{0, 100, 40}},
       .size = {{1, 100, 50}}},
      {.type = "grain",
       .label = "Film grain",
       .about = "moving film grain",
       .code = 18,
       .amount = {{0, 100, 25}},
       .size = {{0, 100, 20}}},
      {.type = "pixelate",
       .label = "Pixelate",
       .about = "large squares",
       .code = 19,
       .amount = {{0, 100, 30}}},
      {.type = "mirror",
       .label = "Mirror",
       .about = "one half on both sides; angle 0 shows the left half, 90 the upper one; to flip a "
                "clip use set_clip_properties",
       .code = 20,
       .angle = {{0, 360, 0}}},
      {.type = "rgb_split",
       .label = "Colour split",
       .about = "red and blue moved apart along the angle",
       .code = 21,
       .amount = {{0, 100, 20}},
       .angle = {{0, 360, 0}}},
      {.type = "scan_lines",
       .label = "Scan lines",
       .about = "dark lines, like an old television",
       .code = 22,
       .amount = {{0, 100, 40}},
       .size = {{0, 100, 20}}},
      {.type = "glitch",
       .label = "Glitch",
       .about = "bands that jump, like a broken signal",
       .code = 23,
       .amount = {{0, 100, 40}}},
      {.type = "edges",
       .label = "Edges",
       .about = "only outlines, bright on black",
       .code = 24,
       .amount = {{0, 100, 100}}},
      {.type = "wave",
       .label = "Waves",
       .about = "the picture sways like under water; size is the length of the waves",
       .code = 25,
       .amount = {{0, 100, 30}},
       .size = {{0, 100, 30}}},
      {.type = "chroma_key",
       .label = "Remove a colour",
       .about = "green screen: this hue becomes transparent; 120 is green, 225 blue; size is how "
                "soft",
       .code = 26,
       .transparent = true,
       .amount = {{0, 100, 40}},
       .size = {{0, 100, 20}},
       .hue = {{0, 360, 120}}},
      {.type = "luma_key",
       .label = "Remove dark or bright",
       .about = "dark parts become transparent above 0, bright ones below; size is how soft",
       .code = 27,
       .transparent = true,
       .amount = {{-100, 100, 20}},
       .size = {{0, 100, 10}}},
  };
  return kinds;
}

const EffectKind& kind_of(const Effect& effect) {
  return *std::ranges::find(effect_kinds(), effect.type.name(), &EffectKind::type);
}

const std::array<EffectSetting, 4>& effect_settings() {
  static const std::array<EffectSetting, 4> settings = {{
      {"amount_percent", "Amount", "%", &EffectKind::amount, &EffectValues::amount,
       given<&Effect::amount_percent>},
      {"size_percent", "Size", "%", &EffectKind::size, &EffectValues::size,
       given<&Effect::size_percent>},
      {"angle_degrees", "Angle", "°", &EffectKind::angle, &EffectValues::angle,
       given<&Effect::angle_degrees>},
      {"hue_degrees", "Hue", "°", &EffectKind::hue, &EffectValues::hue,
       given<&Effect::hue_degrees>},
  }};
  return settings;
}

EffectValues values_of(const Effect& effect, double source_ms) {
  EffectValues values;
  const EffectKind& kind = kind_of(effect);
  for (const EffectSetting& setting : effect_settings()) {
    const std::optional<SettingRange>& range = kind.*setting.range;
    if (range) values.*setting.value = setting.given(effect).value_or(range->preset);
  }
  if (is_amount_animated(effect)) {
    values.amount = value_at(amount_keyframes(effect), source_ms, amount_limits(kind));
  }
  return values;
}

const std::vector<Keyframe>& amount_keyframes(const Effect& effect) {
  static const std::vector<Keyframe> none;
  const std::optional<std::vector<Keyframe>>& keyframes = effect.amount_keyframes.value();
  return keyframes ? *keyframes : none;
}

bool is_amount_animated(const Effect& effect) { return !amount_keyframes(effect).empty(); }

void set_amount_keyframes(Effect& effect, std::vector<Keyframe> keyframes) {
  effect.amount_percent = EffectAmount{};
  effect.amount_keyframes = keyframes.empty() ? std::nullopt : std::optional(std::move(keyframes));
}

Limits amount_limits(const EffectKind& kind) { return {kind.amount->least, kind.amount->most}; }

bool is_enabled(const Effect& effect) { return effect.enabled.value().value_or(true); }

Effect normal(Effect effect) {
  const EffectKind& kind = kind_of(effect);
  const auto clear = [](auto& field, const std::optional<SettingRange>& range) {
    if (range && field.value() && raw(*field.value()) == range->preset) {
      field = std::remove_reference_t<decltype(field)>{};
    }
  };
  clear(effect.amount_percent, kind.amount);
  clear(effect.size_percent, kind.size);
  clear(effect.angle_degrees, kind.angle);
  clear(effect.hue_degrees, kind.hue);
  if (is_enabled(effect)) effect.enabled = EffectEnabled{};
  if (const std::optional<Mask>& mask = effect.mask.value()) {
    effect.mask = std::optional(normal(*mask));
  }
  return effect;
}

bool same_effects(const EffectsField& a, const EffectsField& b) {
  static const std::vector<Effect> none;
  const std::vector<Effect>& first = a.value() ? *a.value() : none;
  const std::vector<Effect>& second = b.value() ? *b.value() : none;
  return std::ranges::equal(first, second, [](const Effect& x, const Effect& y) {
    return x.type.value() == y.type.value() && is_enabled(x) == is_enabled(y) &&
           values_of(x, 0) == values_of(y, 0) &&
           same_keyframes(amount_keyframes(x), amount_keyframes(y)) &&
           same_masks(x.mask.value(), y.mask.value());
  });
}

bool does_nothing(const Effect& effect, double source_ms) {
  return !is_enabled(effect) ||
         (kind_of(effect).amount && values_of(effect, source_ms).amount == 0);
}

const std::vector<Effect>& effects_of(const Clip& clip) {
  static const std::vector<Effect> none;
  const std::optional<std::vector<Effect>>& effects = clip.effects.value();
  return effects ? *effects : none;
}

}  // namespace editor
