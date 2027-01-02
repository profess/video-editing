#include "playback/mask_place.hpp"

#include <cmath>

#include "document/masks.hpp"

namespace editor {

std::optional<MaskNow> mask_now(const Mask& mask, const Placement& place, double source_ms) {
  if (!is_known_at(mask, source_ms)) return std::nullopt;
  if (has_person(mask)) {
    return MaskNow{.areas = {}, .inverted = is_inverted(mask), .person = true};
  }
  // Negative for flips.
  const double across = std::abs(place.across);
  const double down = std::abs(place.down);
  const bool mirrored = (place.across < 0) != (place.down < 0);
  MaskNow now{
      .areas = {}, .feather = feather_percent(mask) / 100.0 / down, .inverted = is_inverted(mask)};
  for (const MaskArea& area : mask.areas) {
    const AreaAt at = area_at(area, source_ms);
    if (at.width == 0 || at.height == 0) continue;
    now.areas.push_back({.ellipse = area.shape.name() == "ellipse",
                         .x = (at.x / 1000 - place.left) / place.across,
                         .y = (at.y / 1000 - place.top) / place.down,
                         .width = at.width / 1000 / across,
                         .height = at.height / 1000 / down,
                         .rotation = static_cast<double>(mirrored ? -rotation_degrees(area)
                                                                  : rotation_degrees(area)),
                         .corner = corner_percent(area) / 100.0});
  }
  return now;
}

}  // namespace editor
