#include "operations/support/properties_view.hpp"

#include <cmath>
#include <functional>
#include <map>

#include "document/animation.hpp"
#include "document/effects.hpp"
#include "document/generic.hpp"
#include "document/masks.hpp"
#include "document/properties.hpp"
#include "document/sound_effects.hpp"

namespace editor {

namespace {

rfl::Generic rounded(double value) { return rfl::Generic(std::round(value * 10) / 10); }

/// Where an item is, and how to convert between its stored times and those of the timeline.
struct Span {
  Ms start = 0;
  Ms end = 0;
  std::function<Ms(Ms)> stored;
  std::function<Ms(Ms)> shown;
};
Span span_of(const Clip& clip) {
  return {clip.timeline_start_ms, end_ms(clip), [&](Ms at) { return source_at(clip, at); },
          [&](Ms at) { return timeline_at(clip, at); }};
}

/// The keyframes inside the item, at timeline times, and the values at its edges.
rfl::Generic animation_view(const std::vector<Keyframe>& keyframes, Limits limits,
                            const Span& span) {
  const Ms first = span.stored(span.start);
  const Ms last = span.stored(span.end);
  rfl::Generic::Array inside;
  for (const Keyframe& keyframe : keyframes) {
    if (keyframe.at_ms < first || keyframe.at_ms > last) continue;
    rfl::Generic::Object one;
    one["at_ms"] = rfl::Generic(span.shown(keyframe.at_ms));
    one["value"] = rfl::Generic(keyframe.value);
    one["easing"] = rfl::Generic(keyframe.easing.value().name());
    inside.emplace_back(one);
  }
  rfl::Generic::Object entry;
  entry["keyframes"] = rfl::Generic(inside);
  entry["value_at_start"] = rounded(value_at(keyframes, static_cast<double>(first), limits));
  entry["value_at_end"] = rounded(value_at(keyframes, static_cast<double>(last), limits));
  return rfl::Generic(entry);
}

void add_animations(const std::optional<Animations>& animations, ItemKind kind, const Span& span,
                    rfl::Generic::Object& view) {
  if (!animations) return;
  rfl::Generic::Object all;
  for (const Animation& animation : *animations) {
    const std::string property = animation.property.name();
    all[property] = animation_view(animation.keyframes, limits_of(kind, property), span);
  }
  view["keyframes"] = rfl::Generic(all);
}

/// Up to this many places of a mask are shown.
constexpr std::size_t kPlacesShown = 10;

void add_place(const AreaAt& at, rfl::Generic::Object& view) {
  // Thousandths, in percent.
  const auto percent = [](double value) { return rounded(value / 10); };
  view["x_percent"] = percent(at.x);
  view["y_percent"] = percent(at.y);
  view["width_percent"] = percent(at.width);
  view["height_percent"] = percent(at.height);
}

/// In the form that set_mask takes, with timeline times. The places at the clip's edges are
/// filled in, so that the same movement comes out if they are given back.
rfl::Generic mask_view(const Mask& mask, const Clip& clip) {
  rfl::Generic::Array areas;
  for (const MaskArea& area : mask.areas) {
    rfl::Generic::Object one;
    one["shape"] = rfl::Generic(area.shape.name());
    if (is_person(area)) {
      areas.emplace_back(one);
      continue;
    }
    if (area.places.size() == 1) {
      add_place(area_at(area, 0), one);
    } else if (area.places.size() > kPlacesShown) {
      one["moving"] = rfl::Generic(true);
      one["place_count"] = rfl::Generic(static_cast<std::int64_t>(area.places.size()));
    } else {
      std::map<Ms, AreaAt> inside;
      for (const Ms at : {clip.source_in_ms, clip.source_out_ms}) {
        inside[timeline_at(clip, at)] = area_at(area, static_cast<double>(at));
      }
      for (const AreaPlace& place : area.places) {
        if (place.at_ms < clip.source_in_ms || place.at_ms > clip.source_out_ms) continue;
        inside[timeline_at(clip, place.at_ms)] = area_at(area, static_cast<double>(place.at_ms));
      }
      rfl::Generic::Array places;
      for (const auto& [at, place] : inside) {
        rfl::Generic::Object entry;
        entry["at_ms"] = rfl::Generic(at);
        add_place(place, entry);
        places.emplace_back(entry);
      }
      one["places"] = rfl::Generic(places);
    }
    if (const int corner = corner_percent(area)) one["corner_percent"] = rfl::Generic(corner);
    if (const int turn = rotation_degrees(area)) one["rotation_degrees"] = rfl::Generic(turn);
    areas.emplace_back(one);
  }
  rfl::Generic::Object view;
  view["areas"] = rfl::Generic(areas);
  if (const int feather = feather_percent(mask)) view["feather_percent"] = rfl::Generic(feather);
  if (is_inverted(mask)) view["inverted"] = rfl::Generic(true);
  return rfl::Generic(view);
}

/// With usual values, so that the agent need not know them.
template <class Effect>
rfl::Generic effects_view(const Clip& clip, const std::vector<Effect>& effects,
                          const auto& settings) {
  rfl::Generic::Array all;
  for (const Effect& effect : effects) {
    rfl::Generic::Object one;
    one["type"] = rfl::Generic(effect.type.name());
    const auto& kind = kind_of(effect);
    for (const auto& setting : settings) {
      const std::optional<SettingRange>& range = kind.*setting.range;
      if (range) one[setting.name] = rfl::Generic(setting.given(effect).value_or(range->preset));
    }
    if (!is_enabled(effect)) one["enabled"] = rfl::Generic(false);
    if constexpr (requires { effect.mask; }) {
      if (is_amount_animated(effect)) {
        one["amount_percent"] =
            animation_view(amount_keyframes(effect), amount_limits(kind), span_of(clip));
      }
      if (const auto& mask = effect.mask.value()) one["mask"] = mask_view(*mask, clip);
      if (is_searched(effect)) one["made_by"] = rfl::Generic("blur_faces");
    }
    all.emplace_back(one);
  }
  return rfl::Generic(all);
}

/// Of a text or shape.
std::optional<rfl::Generic::Object> animations_view(const auto& item, ItemKind kind) {
  rfl::Generic::Object view;
  const Ms start = item.timeline_start_ms;
  add_animations(
      item.animations.value(), kind,
      {start, end_ms(item), [&](Ms at) { return at - start; }, [&](Ms at) { return at + start; }},
      view);
  if (view.empty()) return std::nullopt;
  return view;
}

}  // namespace

std::optional<rfl::Generic::Object> properties_view(const TextItem& item) {
  return animations_view(item, ItemKind::text);
}

std::optional<rfl::Generic::Object> properties_view(const ShapeItem& item) {
  return animations_view(item, ItemKind::shape);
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
    view["effects"] = effects_view(clip, effects_of(clip), effect_settings());
  }
  if (!sound_effects_of(clip).empty()) {
    view["sound_effects"] = effects_view(clip, sound_effects_of(clip), sound_effect_settings());
  }
  if (const auto& mask = clip.mask.value()) view["mask"] = mask_view(*mask, clip);
  if (transition) {
    rfl::Generic::Object shown;
    shown["type"] = rfl::Generic(transition->type.name());
    shown["duration_ms"] = rfl::Generic(transition->duration_ms);
    view["transition_in"] = rfl::Generic(shown);
  }
  add_animations(clip.animations.value(), ItemKind::clip, span_of(clip), view);
  if (view.empty()) return std::nullopt;
  return view;
}

}  // namespace editor
