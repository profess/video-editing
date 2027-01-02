#include "operations/support/properties_view.hpp"

#include <cmath>
#include <functional>

#include "document/animation.hpp"
#include "document/effects.hpp"
#include "document/generic.hpp"
#include "document/properties.hpp"
#include "document/sound_effects.hpp"

namespace editor {

namespace {

rfl::Generic rounded(double value) { return rfl::Generic(std::round(value * 10) / 10); }

/// Every animation with its keyframes inside the item, at timeline times. `stored` and `shown`
/// convert between those and the times that are stored.
void add_animations(const std::optional<Animations>& animations, Ms start, Ms end,
                    const std::function<Ms(Ms)>& stored, const std::function<Ms(Ms)>& shown,
                    rfl::Generic::Object& view) {
  if (!animations) return;
  rfl::Generic::Object all;
  for (const Animation& animation : *animations) {
    rfl::Generic::Array inside;
    for (const Keyframe& keyframe : animation.keyframes) {
      if (keyframe.at_ms < stored(start) || keyframe.at_ms > stored(end)) continue;
      rfl::Generic::Object one;
      one["at_ms"] = rfl::Generic(shown(keyframe.at_ms));
      one["value"] = rfl::Generic(keyframe.value);
      one["easing"] = rfl::Generic(keyframe.easing.value().name());
      inside.emplace_back(one);
    }
    rfl::Generic::Object entry;
    entry["keyframes"] = rfl::Generic(inside);
    entry["value_at_start"] =
        rounded(value_at(animation.keyframes, static_cast<double>(stored(start))));
    entry["value_at_end"] =
        rounded(value_at(animation.keyframes, static_cast<double>(stored(end))));
    all[animation.property.name()] = rfl::Generic(entry);
  }
  view["keyframes"] = rfl::Generic(all);
}

/// With usual values, so that the agent need not know them.
template <class Effect>
rfl::Generic effects_view(const std::vector<Effect>& effects, const auto& settings) {
  rfl::Generic::Array all;
  for (const Effect& effect : effects) {
    rfl::Generic::Object one;
    one["type"] = rfl::Generic(effect.type.name());
    const auto& kind = kind_of(effect);
    const auto values = values_of(effect);
    for (const auto& setting : settings) {
      if (kind.*setting.range) one[setting.name] = rfl::Generic(values.*setting.value);
    }
    if (!is_enabled(effect)) one["enabled"] = rfl::Generic(false);
    all.emplace_back(one);
  }
  return rfl::Generic(all);
}

/// Of a text or shape.
std::optional<rfl::Generic::Object> animations_view(const auto& item) {
  rfl::Generic::Object view;
  const Ms start = item.timeline_start_ms;
  add_animations(
      item.animations.value(), start, end_ms(item), [&](Ms at) { return at - start; },
      [&](Ms at) { return at + start; }, view);
  if (view.empty()) return std::nullopt;
  return view;
}

}  // namespace

std::optional<rfl::Generic::Object> properties_view(const TextItem& item) {
  return animations_view(item);
}

std::optional<rfl::Generic::Object> properties_view(const ShapeItem& item) {
  return animations_view(item);
}

std::optional<rfl::Generic::Object> properties_view(
    const Clip& clip, const std::optional<ActiveTransition>& transition) {
  rfl::Generic::Object view;
  const auto add = [&](const char* name, const auto& field) {
    if (const auto& value = field.value()) view[name] = rfl::Generic(raw(*value));
  };
  if (const int speed = speed_percent(clip); speed != 100) {
    view["speed_percent"] = rfl::Generic(speed);
  }
  add("volume_percent", clip.volume_percent);
  add("muted", clip.muted);
  const Fades fades = fades_of(clip);
  if (fades.in > 0) view["fade_in_ms"] = rfl::Generic(fades.in);
  if (fades.out > 0) view["fade_out_ms"] = rfl::Generic(fades.out);
  add("pan_percent", clip.pan_percent);
  if (clip.channels.value()) view["channels"] = rfl::Generic(channels_of(clip).name());
  add("opacity_percent", clip.opacity_percent);
  add("scale_percent", clip.scale_percent);
  add("x_percent", clip.x_percent);
  add("y_percent", clip.y_percent);
  add("rotation_degrees", clip.rotation_degrees);
  if (clip.fit.value()) view["fit"] = rfl::Generic(fit_of(clip));
  add("brightness_percent", clip.brightness_percent);
  add("contrast_percent", clip.contrast_percent);
  add("saturation_percent", clip.saturation_percent);
  add("warmth_percent", clip.warmth_percent);
  add("shake_percent", clip.shake_percent);
  add("flip_x", clip.flip_x);
  add("flip_y", clip.flip_y);
  add("disabled", clip.disabled);
  if (const auto& processing = clip.processing.value()) {
    add("stabilise_percent", processing->stabilise_percent);
    add("picture_noise_percent", processing->picture_noise_percent);
    add("deinterlace", processing->deinterlace);
    add("smooth_motion", processing->smooth_motion);
    add("isolate_voice_percent", processing->isolate_voice_percent);
  }
  if (!effects_of(clip).empty()) {
    view["effects"] = effects_view(effects_of(clip), effect_settings());
  }
  if (!sound_effects_of(clip).empty()) {
    view["sound_effects"] = effects_view(sound_effects_of(clip), sound_effect_settings());
  }
  if (transition) {
    rfl::Generic::Object shown;
    shown["type"] = rfl::Generic(transition->type.name());
    shown["duration_ms"] = rfl::Generic(transition->duration_ms);
    view["transition_in"] = rfl::Generic(shown);
  }
  add_animations(
      clip.animations.value(), clip.timeline_start_ms, end_ms(clip),
      [&](Ms at) { return source_at(clip, at); }, [&](Ms at) { return timeline_at(clip, at); },
      view);
  if (view.empty()) return std::nullopt;
  return view;
}

}  // namespace editor
