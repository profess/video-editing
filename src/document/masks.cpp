#include "document/masks.hpp"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <utility>

#include "document/effects.hpp"
#include "document/generic.hpp"
#include "document/properties.hpp"

namespace editor {
namespace {

template <class Field, class Value>
Value or_usual(const Field& field, Value usual) {
  const auto& value = field.value();
  return value ? static_cast<Value>(raw(*value)) : usual;
}

AreaAt exactly(const AreaPlace& place) {
  return {.x = static_cast<double>(place.x),
          .y = static_cast<double>(place.y),
          .width = static_cast<double>(place.width),
          .height = static_cast<double>(place.height)};
}

bool is_possible(const AreaPlace& place) {
  const auto middle = [](int value) { return value >= kLeastPlace && value <= kMostPlace; };
  const auto size = [](int value) { return value >= 0 && value <= kMostAreaSize; };
  return middle(place.x) && middle(place.y) && size(place.width) && size(place.height);
}

bool same_place(const AreaPlace& a, const AreaPlace& b) {
  return a.at_ms == b.at_ms && a.x == b.x && a.y == b.y && a.width == b.width &&
         a.height == b.height;
}

bool same_area(const MaskArea& a, const MaskArea& b) {
  return a.shape.value() == b.shape.value() && corner_percent(a) == corner_percent(b) &&
         rotation_degrees(a) == rotation_degrees(b) &&
         std::ranges::equal(a.places, b.places, same_place);
}

}  // namespace

AreaAt area_at(const MaskArea& area, double source_ms) {
  const auto after = std::ranges::upper_bound(
      area.places, source_ms, {}, [](const AreaPlace& p) { return static_cast<double>(p.at_ms); });
  if (after == area.places.begin()) return exactly(*after);
  const AreaPlace& a = *std::prev(after);
  // No line from or to a place where the area isn't there.
  if (after == area.places.end() || a.width == 0 || after->width == 0) return exactly(a);
  const double t =
      (source_ms - static_cast<double>(a.at_ms)) / static_cast<double>(after->at_ms - a.at_ms);
  const auto between = [&](int from, int to) { return from + (to - from) * t; };
  return {.x = between(a.x, after->x),
          .y = between(a.y, after->y),
          .width = between(a.width, after->width),
          .height = between(a.height, after->height)};
}

bool is_person(const MaskArea& area) { return area.shape.name() == "person"; }
bool has_person(const Mask& mask) { return std::ranges::any_of(mask.areas, is_person); }
bool has_person(const Clip& clip) {
  const auto with_person = [](const std::optional<Mask>& mask) {
    return mask && has_person(*mask);
  };
  return with_person(clip.mask.value()) ||
         std::ranges::any_of(effects_of(clip), [&](const Effect& effect) {
           return is_enabled(effect) && with_person(effect.mask.value());
         });
}

int corner_percent(const MaskArea& area) { return or_usual(area.corner_percent, 0); }
int rotation_degrees(const MaskArea& area) { return or_usual(area.rotation_degrees, 0); }
int feather_percent(const Mask& mask) { return or_usual(mask.feather_percent, 0); }
bool is_inverted(const Mask& mask) { return or_usual(mask.inverted, false); }
bool is_searched(const Mask& mask) { return mask.searched.value().has_value(); }
bool is_searched(const Effect& effect) {
  const std::optional<Mask>& mask = effect.mask.value();
  return mask && is_searched(*mask);
}

bool is_known_at(const Mask& mask, double source_ms) {
  const std::optional<SearchedRange>& range = mask.searched.value();
  if (!range) return true;
  return range->start_ms < range->end_ms && source_ms >= static_cast<double>(range->start_ms) &&
         source_ms <= static_cast<double>(range->end_ms);
}

bool is_moving(const Mask& mask) {
  return std::ranges::any_of(mask.areas,
                             [](const MaskArea& area) { return area.places.size() > 1; });
}

bool moves(const Mask& mask) { return is_moving(mask) || is_searched(mask); }

bool has_moving_mask(const Clip& clip) {
  const auto moving = [](const std::optional<Mask>& mask) { return mask && moves(*mask); };
  return moving(clip.mask.value()) ||
         std::ranges::any_of(effects_of(clip),
                             [&](const Effect& effect) { return moving(effect.mask.value()); });
}

bool shows_unsearched(const Clip& clip) {
  if (is_disabled(clip)) return false;
  return std::ranges::any_of(effects_of(clip), [&](const Effect& effect) {
    const std::optional<Mask>& mask = effect.mask.value();
    return is_enabled(effect) && mask &&
           !(is_known_at(*mask, static_cast<double>(clip.source_in_ms)) &&
             is_known_at(*mask, static_cast<double>(clip.source_out_ms)));
  });
}

Mask normal(Mask mask) {
  for (MaskArea& area : mask.areas) {
    if (area.places.size() == 1) area.places.front().at_ms = 0;
    if (corner_percent(area) == 0 || area.shape.name() == "ellipse") {
      area.corner_percent = MaskCorner{};
    }
    if (rotation_degrees(area) == 0) area.rotation_degrees = MaskRotation{};
  }
  if (feather_percent(mask) == 0) mask.feather_percent = MaskFeather{};
  if (!is_inverted(mask)) mask.inverted = MaskInverted{};
  return mask;
}

bool same_masks(const std::optional<Mask>& a, const std::optional<Mask>& b) {
  if (!a || !b) return a.has_value() == b.has_value();
  const std::optional<SearchedRange>& first = a->searched.value();
  const std::optional<SearchedRange>& second = b->searched.value();
  const bool same_range =
      first && second ? first->start_ms == second->start_ms && first->end_ms == second->end_ms
                      : first.has_value() == second.has_value();
  return same_range && feather_percent(*a) == feather_percent(*b) &&
         is_inverted(*a) == is_inverted(*b) && std::ranges::equal(a->areas, b->areas, same_area);
}

std::string problem_of(const Mask& mask, bool of_effect) {
  if (mask.areas.empty() || mask.areas.size() > kMaxAreas) return "an impossible number of areas";
  if (has_person(mask)) {
    const MaskArea& person = mask.areas.front();
    const bool alone = mask.areas.size() == 1 && person.places.empty() &&
                       !person.corner_percent.value() && !person.rotation_degrees.value() &&
                       !mask.feather_percent.value() && !is_searched(mask);
    if (!alone) return "more than a person";
    return mask.inverted.value() && !is_inverted(mask) ? "a usual value" : "";
  }
  for (const MaskArea& area : mask.areas) {
    const std::vector<AreaPlace>& places = area.places;
    if (places.empty() || places.size() > kMaxPlaces) return "an impossible number of places";
    if (places.size() == 1 && places.front().at_ms != 0) return "a time for a single place";
    if (!std::ranges::all_of(places, is_possible)) return "an impossible place";
    const auto wrong_order = [](const AreaPlace& a, const AreaPlace& b) {
      return a.at_ms >= b.at_ms;
    };
    if (std::ranges::adjacent_find(places, wrong_order) != places.end()) {
      return "places out of order";
    }
    if (area.shape.name() == "ellipse" && area.corner_percent.value()) return "a round ellipse";
    if (area.corner_percent.value() && corner_percent(area) == 0) return "a usual value";
    if (area.rotation_degrees.value() && rotation_degrees(area) == 0) return "a usual value";
  }
  if (mask.feather_percent.value() && feather_percent(mask) == 0) return "a usual value";
  if (mask.inverted.value() && !is_inverted(mask)) return "a usual value";
  if (const std::optional<SearchedRange>& range = mask.searched.value()) {
    if (!of_effect) return "a searched range without an effect";
    if (range->start_ms > range->end_ms) return "a searched range that ends before its start";
  }
  return "";
}

void forget_times(Mask& mask, Ms source_ms) {
  for (MaskArea& area : mask.areas) {
    if (area.places.size() <= 1) continue;
    const AreaAt at = area_at(area, static_cast<double>(source_ms));
    const auto whole = [](double value) { return static_cast<int>(std::lround(value)); };
    area.places = {{.at_ms = 0,
                    .x = whole(at.x),
                    .y = whole(at.y),
                    .width = whole(at.width),
                    .height = whole(at.height)}};
  }
  if (is_searched(mask)) mask.searched = std::optional(SearchedRange{});
}

void forget_clip_mask_times(Clip& clip, Ms source_ms) {
  if (std::optional<Mask> mask = clip.mask.value()) {
    forget_times(*mask, source_ms);
    clip.mask = std::move(mask);
  }
}

void forget_effect_mask_times(Clip& clip, Ms source_ms) {
  if (std::optional<std::vector<Effect>> effects = clip.effects.value()) {
    for (Effect& effect : *effects) {
      std::optional<Mask> mask = effect.mask.value();
      if (!mask) continue;
      forget_times(*mask, source_ms);
      effect.mask = std::move(mask);
    }
    clip.effects = std::move(effects);
  }
}

}  // namespace editor
