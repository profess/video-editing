#include "document/animation.hpp"

#include <algorithm>
#include <stdexcept>
#include <utility>

#include "document/generic.hpp"

namespace editor {
namespace {

const std::vector<Keyframe>* find(const std::optional<Animations>& animations,
                                  const std::string& property) {
  if (!animations) return nullptr;
  const auto found = std::ranges::find_if(
      *animations, [&](const Animation& a) { return a.property.name() == property; });
  return found == animations->end() ? nullptr : &found->keyframes;
}

template <int Least, int Most>
constexpr Limits limits(const std::optional<IntBetween<Least, Most>>& /*unused*/) {
  return {Least, Most};
}

}  // namespace

double eased(const std::string& easing, double t) {
  if (easing == "ease_in") return t * t;
  if (easing == "ease_out") return 1 - (1 - t) * (1 - t);
  if (easing == "ease_in_out") return t * t * (3 - 2 * t);
  if (easing == "hold") return 0;
  return t;
}

const std::vector<Keyframe>* keyframes_of(const Clip& clip, const std::string& property) {
  return find(clip.animations.value(), property);
}
const std::vector<Keyframe>* keyframes_of(const TextItem& item, const std::string& property) {
  return find(item.animations.value(), property);
}

const std::vector<Keyframe>* keyframes_of(const ShapeItem& item, const std::string& property) {
  return find(item.animations.value(), property);
}

double value_at(const std::vector<Keyframe>& keyframes, double at_ms) {
  const auto after = std::ranges::find_if(
      keyframes, [&](const Keyframe& k) { return static_cast<double>(k.at_ms) > at_ms; });
  if (after == keyframes.begin()) return after->value;
  const Keyframe& a = *std::prev(after);
  if (after == keyframes.end()) return a.value;
  const double t =
      (at_ms - static_cast<double>(a.at_ms)) / static_cast<double>(after->at_ms - a.at_ms);
  return a.value + (after->value - a.value) * eased(a.easing.value().name(), t);
}

double value_at(const Clip& clip, const std::string& property, double source_ms, int constant) {
  const std::vector<Keyframe>* keyframes = keyframes_of(clip, property);
  return keyframes ? value_at(*keyframes, source_ms) : constant;
}

Limits limits_of(ItemKind kind, const std::string& property) {
  if (kind == ItemKind::shape && (property == "x_percent" || property == "y_percent")) {
    return {-200, 200};
  }
  if (property == "opacity_percent") return limits(OpacityPercent().value());
  if (property == "scale_percent") return limits(ScalePercent().value());
  if (property == "x_percent") return limits(XPercent().value());
  if (property == "y_percent") return limits(YPercent().value());
  if (property == "volume_percent") return limits(VolumePercent().value());
  throw std::logic_error("no property " + property);
}

bool can_animate(const Track& track, ItemKind kind, const std::string& property) {
  if (is_audio(track)) return property == "volume_percent";
  if (kind == ItemKind::text) return property == "opacity_percent" || property == "scale_percent";
  return kind == ItemKind::clip || property != "volume_percent";
}

std::vector<Keyframe> in_other_order(const std::vector<Keyframe>& keyframes) {
  const auto mirrored = [](const Easing& easing) {
    if (easing.name() == "ease_in") return Easing::make<"ease_out">();
    if (easing.name() == "ease_out") return Easing::make<"ease_in">();
    return easing;
  };
  std::vector<Keyframe> result(keyframes.rbegin(), keyframes.rend());
  for (std::size_t i = 0; i < result.size(); ++i) {
    // The stretch after result[i] began at the keyframe that now follows it.
    result[i].easing = i + 1 < result.size()
                           ? mirrored(keyframes[keyframes.size() - 2 - i].easing.value())
                           : Easing::make<"linear">();
  }
  return result;
}

void set_keyframes(AnimationsField& field, const std::string& property,
                   std::vector<Keyframe> keyframes) {
  Animations animations = field.value().value_or(Animations());
  std::erase_if(animations, [&](const Animation& a) { return a.property.name() == property; });
  if (!keyframes.empty()) {
    animations.push_back({AnimatedProperty::from_string(property).value(), std::move(keyframes)});
    std::ranges::sort(animations, {}, [](const Animation& a) { return a.property.name(); });
  }
  field = animations.empty() ? std::nullopt : std::optional(std::move(animations));
}

}  // namespace editor
