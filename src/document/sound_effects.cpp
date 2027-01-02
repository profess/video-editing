#include "document/sound_effects.hpp"

#include <algorithm>

#include "document/generic.hpp"

namespace editor {
namespace {

template <auto Field>
std::optional<int> given(const SoundEffect& effect) {
  const auto& value = (effect.*Field).value();
  return value ? std::optional<int>(raw(*value)) : std::nullopt;
}

}  // namespace

const std::vector<SoundEffectKind>& sound_effect_kinds() {
  static const std::vector<SoundEffectKind> kinds = {
      {.type = "reduce_noise",
       .label = "Reduce noise",
       .about = "takes away steady background noise",
       .amount = {{0, 100, 50}}},
      {.type = "remove_hum",
       .label = "Remove hum",
       .about = "takes away the hum of mains power",
       .amount = {{0, 100, 80}},
       .frequency = {{45, 65, 50}}},
      {.type = "high_pass",
       .label = "Low cut",
       .about = "takes away everything lower: rumble, boom",
       .frequency = {{20, 2000, 80}}},
      {.type = "low_pass",
       .label = "High cut",
       .about = "takes away everything higher: hiss",
       .frequency = {{200, 20000, 8000}}},
      {.type = "bass",
       .label = "Bass",
       .about = "more or less of the low tones",
       .amount = {{-100, 100, 30}}},
      {.type = "presence",
       .label = "Presence",
       .about = "makes a voice clearer",
       .amount = {{-100, 100, 30}}},
      {.type = "treble",
       .label = "Treble",
       .about = "more or less of the high tones",
       .amount = {{-100, 100, 30}}},
      {.type = "deess",
       .label = "Soften “s”",
       .about = "softens sharp s sounds",
       .amount = {{0, 100, 40}}},
      {.type = "compress",
       .label = "Compressor",
       .about = "quiet and loud parts come closer together",
       .amount = {{0, 100, 40}}},
      {.type = "gate",
       .label = "Gate",
       .about = "makes the pauses quieter",
       .amount = {{0, 100, 30}}},
      {.type = "echo",
       .label = "Echo",
       .about = "two repeats",
       .amount = {{0, 100, 30}},
       .time = {{50, 1000, 250}}},
      {.type = "room", .label = "Room", .about = "sounds like a room", .amount = {{0, 100, 30}}},
      {.type = "telephone", .label = "Telephone", .about = "like a voice on the phone"},
      {.type = "pitch",
       .label = "Pitch",
       .about = "a lower or higher voice at the same speed",
       .semitones = {{-12, 12, 4}}},
  };
  return kinds;
}

const SoundEffectKind& kind_of(const SoundEffect& effect) {
  return *std::ranges::find(sound_effect_kinds(), effect.type.name(), &SoundEffectKind::type);
}

const std::array<SoundEffectSetting, 4>& sound_effect_settings() {
  static const std::array<SoundEffectSetting, 4> settings = {{
      {"amount_percent", "Amount", "%", &SoundEffectKind::amount, &SoundEffectValues::amount,
       given<&SoundEffect::amount_percent>},
      {"frequency_hz", "Frequency", "Hz", &SoundEffectKind::frequency,
       &SoundEffectValues::frequency, given<&SoundEffect::frequency_hz>},
      {"time_ms", "Time", "ms", &SoundEffectKind::time, &SoundEffectValues::time,
       given<&SoundEffect::time_ms>},
      {"semitones", "Semitones", "", &SoundEffectKind::semitones, &SoundEffectValues::semitones,
       given<&SoundEffect::semitones>},
  }};
  return settings;
}

SoundEffectValues values_of(const SoundEffect& effect) {
  SoundEffectValues values;
  const SoundEffectKind& kind = kind_of(effect);
  for (const SoundEffectSetting& setting : sound_effect_settings()) {
    const std::optional<SettingRange>& range = kind.*setting.range;
    if (range) values.*setting.value = setting.given(effect).value_or(range->preset);
  }
  return values;
}

bool is_enabled(const SoundEffect& effect) { return effect.enabled.value().value_or(true); }

SoundEffect normal(SoundEffect effect) {
  const SoundEffectKind& kind = kind_of(effect);
  const auto clear = [](auto& field, const std::optional<SettingRange>& range) {
    if (range && field.value() && raw(*field.value()) == range->preset) {
      field = std::remove_reference_t<decltype(field)>{};
    }
  };
  clear(effect.amount_percent, kind.amount);
  clear(effect.frequency_hz, kind.frequency);
  clear(effect.time_ms, kind.time);
  clear(effect.semitones, kind.semitones);
  if (is_enabled(effect)) effect.enabled = EffectEnabled{};
  return effect;
}

bool same_effects(const SoundEffectsField& a, const SoundEffectsField& b) {
  static const std::vector<SoundEffect> none;
  const std::vector<SoundEffect>& first = a.value() ? *a.value() : none;
  const std::vector<SoundEffect>& second = b.value() ? *b.value() : none;
  return std::ranges::equal(first, second, [](const SoundEffect& x, const SoundEffect& y) {
    return x.type.value() == y.type.value() && is_enabled(x) == is_enabled(y) &&
           values_of(x) == values_of(y);
  });
}

bool does_nothing(const SoundEffect& effect) {
  const SoundEffectKind& kind = kind_of(effect);
  const SoundEffectValues values = values_of(effect);
  return !is_enabled(effect) || (kind.amount && values.amount == 0) ||
         (kind.semitones && values.semitones == 0);
}

const std::vector<SoundEffect>& sound_effects_of(const Clip& clip) {
  static const std::vector<SoundEffect> none;
  const std::optional<std::vector<SoundEffect>>& effects = clip.sound_effects.value();
  return effects ? *effects : none;
}

}  // namespace editor
