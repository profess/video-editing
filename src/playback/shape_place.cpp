#include "playback/shape_place.hpp"

#include <cmath>
#include <numbers>

#include "document/animation.hpp"
#include "document/shapes.hpp"
#include "playback/frames.hpp"

namespace editor {

ShapeLayer shape_layer(const ShapeItem& item, std::int64_t frame, int fps, int canvas_width,
                       int canvas_height) {
  const ShapeStyle& style = item.style;
  const double at =
      static_cast<double>(frame) * 1000 / fps - static_cast<double>(item.timeline_start_ms);
  const auto value = [&](const char* property, double constant) {
    const auto* keyframes = keyframes_of(item, property);
    return keyframes ? value_at(*keyframes, at, limits_of(ItemKind::shape, property)) : constant;
  };
  const double scale = value("scale_percent", 100) / 100;
  ShapeLayer layer{
      .item_id = item.id,
      .shape = item.shape.name(),
      .style = style,
      .place = {.centre_x = (0.5 + value("x_percent", x_percent(style)) / 100) * canvas_width,
                .centre_y = (0.5 + value("y_percent", y_percent(style)) / 100) * canvas_height,
                .width = width_percent(style) / 100 * canvas_width * scale,
                .height = height_percent(style) / 100 * canvas_height * scale,
                .rotation = static_cast<double>(rotation_degrees(style)),
                .opacity = value("opacity_percent", opacity_percent(style)) / 100}};
  if (reveal_of(style) != "none") {
    const std::int64_t first = project_frame(item.timeline_start_ms, fps);
    const std::int64_t end = project_frame(end_ms(item), fps);
    layer.revealed = static_cast<double>(frame + 1 - first) / static_cast<double>(end - first);
  }
  return layer;
}

std::vector<std::array<double, 2>> shape_corners(const std::string& shape) {
  if (shape == "triangle") return {{0, -1}, {1, 1}, {-1, 1}};
  if (shape == "arrow") {
    constexpr double kHead = 0.2;  // where it begins
    constexpr double kShaft = 1.0 / 3;
    return {{-1, -kShaft}, {kHead, -kShaft}, {kHead, -1}, {1, 0},
            {kHead, 1},    {kHead, kShaft},  {-1, kShaft}};
  }
  std::vector<std::array<double, 2>> corners;
  if (shape == "star") {
    for (int i = 0; i < 10; ++i) {
      const double angle = (i * 36 - 90) * std::numbers::pi / 180;
      const double radius = i % 2 == 0 ? 1 : 0.45;
      corners.push_back({radius * std::cos(angle), radius * std::sin(angle)});
    }
  }
  return corners;
}

}  // namespace editor
