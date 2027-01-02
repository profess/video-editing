#include "operations/support/properties_view.hpp"

#include <algorithm>
#include <cmath>
#include <functional>

#include "document/animation.hpp"
#include "document/effects.hpp"
#include "document/generic.hpp"
#include "document/properties.hpp"
#include "document/time_map.hpp"
#include "document/transition_kinds.hpp"

namespace editor {

namespace {

rfl::Generic rounded(double value) { return rfl::Generic(std::round(value * 10) / 10); }

/// Every animation with its keyframes inside the item, at timeline times and in their order.
/// `stored` and `shown` convert between those and the times that are stored.
void add_animations(const std::optional<Animations>& animations, Ms start, Ms end,
                    const std::function<Ms(Ms)>& stored, const std::function<Ms(Ms)>& shown,
                    rfl::Generic::Object& view, bool backwards = false) {
  if (!animations) return;
  rfl::Generic::Object all;
  for (const Animation& animation : *animations) {
    rfl::Generic::Array inside;
    const auto [least, most] = std::minmax({stored(start), stored(end)});
    for (const Keyframe& keyframe :
         backwards ? in_other_order(animation.keyframes) : animation.keyframes) {
      if (keyframe.at_ms < least || keyframe.at_ms > most) continue;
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

/// How the speed of a clip with points changes, in at most 10 steps.
rfl::Generic time_view(const Clip& clip) {
  constexpr std::size_t kMost = 10;
  /// Neighbours that go the same way; a freeze alone.
  std::vector<std::vector<TimeLine>> parts;
  bool apart = true;
  for (const TimeLine& line : lines_of(clip)) {
    if (line.jump) {
      apart = true;
      continue;
    }
    apart = apart || line.stands_still() || parts.back().back().stands_still() ||
            parts.back().back().goes_up() != line.goes_up();
    if (apart) parts.emplace_back();
    parts.back().push_back(line);
    apart = false;
  }
  const std::size_t more = parts.size() > kMost ? parts.size() - kMost : 0;
  if (more > 0) parts.resize(kMost);
  std::size_t count = 0;
  for (const auto& part : parts) count += part.size();
  // How many steps each part gets: one less for the largest until all fit.
  std::vector<std::size_t> steps;
  for (const auto& part : parts) steps.push_back(part.size());
  for (; count > kMost; --count) --*std::ranges::max_element(steps);
  rfl::Generic::Array speeds;
  for (std::size_t i = 0; i < parts.size(); ++i) {
    const std::vector<TimeLine>& lines = parts[i];
    for (std::size_t step = 0; step < steps[i]; ++step) {
      const TimeLine& first = lines[step * lines.size() / steps[i]];
      const TimeLine& last = lines[(step + 1) * lines.size() / steps[i] - 1];
      speeds.push_back(rfl::Generic(
          object({{"at_ms", clip.timeline_start_ms + first.at_ms},
                  {"speed_percent",
                   line_speed({first.at_ms, last.end_ms, first.source_ms, last.source_end_ms})}})));
    }
  }
  rfl::Generic::Object view;
  view["kind"] = rfl::Generic(time_kind(clip));
  view["speeds"] = rfl::Generic(std::move(speeds));
  if (more > 0) view["more"] = rfl::Generic(static_cast<std::int64_t>(more));
  return rfl::Generic(std::move(view));
}

/// With usual values, so that the agent need not know them.
rfl::Generic effects_view(const std::vector<Effect>& effects) {
  rfl::Generic::Array all;
  for (const Effect& effect : effects) {
    rfl::Generic::Object one;
    one["type"] = rfl::Generic(effect.type.name());
    const EffectKind& kind = kind_of(effect);
    const EffectValues values = values_of(effect);
    for (const EffectSetting& setting : effect_settings()) {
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
  if (has_time_map(clip)) {
    view["time"] = time_view(clip);
  } else if (const int speed = speed_percent(clip); speed != 100) {
    view["speed_percent"] = rfl::Generic(speed);
  }
  add("volume_percent", clip.volume_percent);
  add("muted", clip.muted);
  const Fades fades = fades_of(clip);
  if (fades.in > 0) view["fade_in_ms"] = rfl::Generic(fades.in);
  if (fades.out > 0) view["fade_out_ms"] = rfl::Generic(fades.out);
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
  if (!effects_of(clip).empty()) view["effects"] = effects_view(effects_of(clip));
  if (transition) {
    rfl::Generic::Object shown;
    const TransitionKind& kind = kind_of(*transition->asked);
    const TransitionValues values = values_of(*transition->asked);
    shown["type"] = rfl::Generic(kind.type);
    shown["duration_ms"] = rfl::Generic(transition->duration_ms);
    if (kind.angles != Angles::none) shown["angle_degrees"] = rfl::Generic(values.angle);
    if (kind.has_color) shown["color"] = rfl::Generic(values.color);
    if (values.easing != kind.easing) shown["easing"] = rfl::Generic(values.easing);
    view["transition_in"] = rfl::Generic(shown);
  }
  if (const auto& animations = clip.animations.value();
      animations && direction(clip) == Direction::mixed) {
    rfl::Generic::Array names;
    for (const Animation& animation : *animations) {
      names.push_back(rfl::Generic(animation.property.name()));
    }
    view["keyframes"] = rfl::Generic("follow the source");
    view["animated"] = rfl::Generic(std::move(names));
    return view;
  }
  add_animations(
      clip.animations.value(), clip.timeline_start_ms, end_ms(clip),
      [&](Ms at) { return source_at(clip, at); }, [&](Ms at) { return timeline_at(clip, at); },
      view, direction(clip) == Direction::backwards);
  if (view.empty()) return std::nullopt;
  return view;
}

}  // namespace editor
