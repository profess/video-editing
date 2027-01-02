#include "playback/placement.hpp"

#include "document/animation.hpp"
#include "document/properties.hpp"

namespace editor {

Rect contain_rect(int width, int height, int canvas_width, int canvas_height) {
  const std::int64_t w = width;
  const std::int64_t h = height;
  Rect rect;
  if (w * canvas_height > canvas_width * h) {
    rect.width = canvas_width;
    rect.height = static_cast<int>(divide(h * canvas_width, w));
  } else {
    rect.height = canvas_height;
    rect.width = static_cast<int>(divide(w * canvas_height, h));
  }
  rect.x = (canvas_width - rect.width) / 2;
  rect.y = (canvas_height - rect.height) / 2;
  return rect;
}

Placement placed(const Rect& rect) {
  return {.centre_x = rect.x + rect.width / 2.0,
          .centre_y = rect.y + rect.height / 2.0,
          .width = static_cast<double>(rect.width),
          .height = static_cast<double>(rect.height)};
}

Placement placement_of(const Clip& clip, int width, int height, int canvas_width, int canvas_height,
                       double source_ms) {
  const auto value = [&](const char* property, int constant) {
    return value_at(clip, property, source_ms, constant);
  };
  const std::string fit = fit_of(clip);
  Placement place =
      placed(fit == "contain" ? contain_rect(width, height, canvas_width, canvas_height)
                              : Rect{0, 0, canvas_width, canvas_height});
  if (fit == "cover") {
    const double w = static_cast<double>(width) * canvas_height;
    const double h = static_cast<double>(canvas_width) * height;
    if (w > h) {
      place.across = h / w;
      place.left = (1 - place.across) / 2;
    } else {
      place.down = w / h;
      place.top = (1 - place.down) / 2;
    }
  }
  const double scale = value("scale_percent", scale_percent(clip)) / 100;
  place.width *= scale;
  place.height *= scale;
  place.centre_x += value("x_percent", x_percent(clip)) / 100 * canvas_width;
  place.centre_y += value("y_percent", y_percent(clip)) / 100 * canvas_height;
  place.rotation = value("rotation_degrees", rotation_degrees(clip));
  place.opacity = value("opacity_percent", opacity_percent(clip)) / 100;
  if (is_flipped_x(clip)) {
    place.left += place.across;
    place.across = -place.across;
  }
  if (is_flipped_y(clip)) {
    place.top += place.down;
    place.down = -place.down;
  }
  return place;
}

bool covers(const Placement& place, int canvas_width, int canvas_height) {
  return place.opacity >= 1 && place.rotation == 0 && place.centre_x - place.width / 2 <= 0 &&
         place.centre_y - place.height / 2 <= 0 &&
         place.centre_x + place.width / 2 >= canvas_width &&
         place.centre_y + place.height / 2 >= canvas_height;
}

}  // namespace editor
