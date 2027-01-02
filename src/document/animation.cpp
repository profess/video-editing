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

template <auto Field>
ClipProperty row(const char* name, const char* part) {
  return {.name = name,
          .limits = limits((Clip().*Field).value()),
          .part = part,
          .has_constant = [](const Clip& clip) { return (clip.*Field).value().has_value(); },
          .clear_constant =
              [](Clip& clip) { clip.*Field = std::remove_cvref_t<decltype(clip.*Field)>{}; },
          .copy_constant = [](const Clip& from, Clip& to) { to.*Field = from.*Field; }};
}

}  // namespace

double eased(const std::string& easing, double t) {
  if (easing == "ease_in") return t * t;
  if (easing == "ease_out") return 1 - (1 - t) * (1 - t);
  if (easing == "ease_in_out") return t * t * (3 - 2 * t);
  if (easing == "hold") return 0;
  if (easing == "overshoot") {
    const double left = t - 1;
    return 1 + 2.70158 * left * left * left + 1.70158 * left * left;
  }
  if (easing == "bounce") {
    constexpr double b = 7.5625;
    const auto fall = [&](double middle, double lowest) {
      return b * (t - middle / 2.75) * (t - middle / 2.75) + lowest;
    };
    if (t < 1 / 2.75) return fall(0, 0);
    if (t < 2 / 2.75) return fall(1.5, 0.75);
    if (t < 2.5 / 2.75) return fall(2.25, 0.9375);
    return fall(2.625, 0.984375);
  }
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

bool same_keyframes(const std::vector<Keyframe>& a, const std::vector<Keyframe>& b) {
  return std::ranges::equal(a, b, [](const Keyframe& x, const Keyframe& y) {
    return x.at_ms == y.at_ms && x.value == y.value && x.easing.value() == y.easing.value();
  });
}

double value_at(const std::vector<Keyframe>& keyframes, double at_ms, Limits limits) {
  const auto after = std::ranges::find_if(
      keyframes, [&](const Keyframe& k) { return static_cast<double>(k.at_ms) > at_ms; });
  if (after == keyframes.begin()) return after->value;
  const Keyframe& a = *std::prev(after);
  if (after == keyframes.end()) return a.value;
  const double t =
      (at_ms - static_cast<double>(a.at_ms)) / static_cast<double>(after->at_ms - a.at_ms);
  return std::clamp(a.value + (after->value - a.value) * eased(a.easing.value().name(), t),
                    static_cast<double>(limits.least), static_cast<double>(limits.most));
}

double value_at(const Clip& clip, const std::string& property, double source_ms, int constant) {
  const std::vector<Keyframe>* keyframes = keyframes_of(clip, property);
  return keyframes ? value_at(*keyframes, source_ms, clip_property(property).limits) : constant;
}

const std::vector<ClipProperty>& clip_properties() {
  static const std::vector<ClipProperty> rows = {
      row<&Clip::opacity_percent>("opacity_percent", "place"),
      row<&Clip::scale_percent>("scale_percent", "place"),
      row<&Clip::x_percent>("x_percent", "place"),
      row<&Clip::y_percent>("y_percent", "place"),
      row<&Clip::rotation_degrees>("rotation_degrees", "place"),
      row<&Clip::brightness_percent>("brightness_percent", "look"),
      row<&Clip::contrast_percent>("contrast_percent", "look"),
      row<&Clip::saturation_percent>("saturation_percent", "look"),
      row<&Clip::warmth_percent>("warmth_percent", "look"),
      row<&Clip::volume_percent>("volume_percent", "sound"),
  };
  return rows;
}

const ClipProperty& clip_property(const std::string& name) {
  const auto found = std::ranges::find(clip_properties(), name, &ClipProperty::name);
  if (found == clip_properties().end()) throw std::logic_error("no property " + name);
  return *found;
}

Limits limits_of(ItemKind kind, const std::string& property) {
  if (kind == ItemKind::shape && (property == "x_percent" || property == "y_percent")) {
    return {-200, 200};
  }
  return clip_property(property).limits;
}

bool can_animate(const Track& track, ItemKind kind, const std::string& property) {
  if (kind == ItemKind::clip) return !is_audio(track) || clip_property(property).part == "sound";
  if (property == "opacity_percent" || property == "scale_percent") return true;
  return kind == ItemKind::shape && (property == "x_percent" || property == "y_percent");
}

bool has_mirror_image(const Easing& easing) {
  const std::string name = easing.name();
  return name != "hold" && name != "overshoot" && name != "bounce";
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
