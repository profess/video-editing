#include "timeline/picture_place.hpp"

#include <cmath>
#include <numbers>

#include "document/properties.hpp"
#include "playback/placement.hpp"

namespace editor {
namespace {

Placement place_at(const Clip& clip, const AssetInfo& asset, int width, int height, Ms at) {
  return placement_of(clip, asset.width, asset.height, width, height,
                      static_cast<double>(source_at(clip, at)));
}

Point turned(const Point& p, double degrees) {
  const double angle = degrees * std::numbers::pi / 180;
  return {p[0] * std::cos(angle) - p[1] * std::sin(angle),
          p[0] * std::sin(angle) + p[1] * std::cos(angle)};
}

}  // namespace

Point picture_to_canvas(const Clip& clip, const AssetInfo& asset, int canvas_width,
                        int canvas_height, Ms at, const Point& percent) {
  const Placement place = place_at(clip, asset, canvas_width, canvas_height, at);
  const Point from_middle =
      turned({((percent[0] / 100 - place.left) / place.across - 0.5) * place.width,
              ((percent[1] / 100 - place.top) / place.down - 0.5) * place.height},
             place.rotation);
  return {place.centre_x + from_middle[0], place.centre_y + from_middle[1]};
}

Point canvas_to_picture(const Clip& clip, const AssetInfo& asset, int canvas_width,
                        int canvas_height, Ms at, const Point& pixels) {
  const Placement place = place_at(clip, asset, canvas_width, canvas_height, at);
  const Point from_middle =
      turned({pixels[0] - place.centre_x, pixels[1] - place.centre_y}, -place.rotation);
  return {((from_middle[0] / place.width + 0.5) * place.across + place.left) * 100,
          ((from_middle[1] / place.height + 0.5) * place.down + place.top) * 100};
}

}  // namespace editor
