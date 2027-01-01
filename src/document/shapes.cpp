#include "document/shapes.hpp"

#include <algorithm>
#include <cmath>
#include <type_traits>

namespace editor {
namespace {

constexpr double kUsualSize = 30;

/// Of a number with limits.
template <class Field>
auto given(const Field& field, auto usual) {
  const auto& value = field.value();
  return value ? value->value() : usual;
}

std::string upper(std::string color) {
  std::ranges::transform(color, color.begin(), [](char c) {
    return c >= 'a' && c <= 'f' ? static_cast<char>(c - 'a' + 'A') : c;
  });
  return color;
}

template <class Field>
void drop(Field& field, bool usual) {
  if (usual) field = Field{};
}

/// To two places, and absent at the usual value.
template <class Field>
void round_or_drop(Field& field, double usual) {
  using Value = std::remove_cvref_t<decltype(*field.value())>;
  if (!field.value()) return;
  const double rounded = std::round(field.value()->value() * 100) / 100;
  field = rounded == usual ? Field{} : Field(Value(rounded));
}

}  // namespace

double x_percent(const ShapeStyle& style) { return given(style.x_percent, 0.0); }
double y_percent(const ShapeStyle& style) { return given(style.y_percent, 0.0); }
double width_percent(const ShapeStyle& style) { return given(style.width_percent, kUsualSize); }
double height_percent(const ShapeStyle& style) { return given(style.height_percent, kUsualSize); }
int rotation_degrees(const ShapeStyle& style) { return given(style.rotation_degrees, 0); }
int opacity_percent(const ShapeStyle& style) { return given(style.opacity_percent, 100); }

std::string color_of(const ShapeStyle& style) {
  const auto& value = style.color.value();
  return value ? value->value() : "#FFFFFF";
}

std::optional<std::string> second_color(const ShapeStyle& style) {
  const auto& value = style.second_color.value();
  return value ? std::optional(value->value()) : std::nullopt;
}

int gradient_degrees(const ShapeStyle& style) { return given(style.gradient_degrees, 0); }
int corner_percent(const ShapeStyle& style) { return given(style.corner_percent, 0); }
double outline_percent(const ShapeStyle& style) { return given(style.outline_percent, 0.0); }

std::string outline_color(const ShapeStyle& style) {
  const auto& value = style.outline_color.value();
  return value ? value->value() : "#000000";
}

bool is_filled(const ShapeStyle& style) { return style.filled.value().value_or(true); }

std::string reveal_of(const ShapeStyle& style) {
  const auto& value = style.reveal.value();
  return value ? value->name() : "none";
}

ShapeStyle normal(ShapeStyle style) {
  round_or_drop(style.x_percent, 0);
  round_or_drop(style.y_percent, 0);
  round_or_drop(style.width_percent, kUsualSize);
  round_or_drop(style.height_percent, kUsualSize);
  round_or_drop(style.outline_percent, 0);
  drop(style.rotation_degrees, rotation_degrees(style) == 0);
  drop(style.opacity_percent, opacity_percent(style) == 100);
  drop(style.color, upper(color_of(style)) == "#FFFFFF");
  drop(style.gradient_degrees, gradient_degrees(style) == 0);
  drop(style.corner_percent, corner_percent(style) == 0);
  drop(style.outline_color, upper(outline_color(style)) == "#000000");
  drop(style.filled, is_filled(style));
  drop(style.reveal, reveal_of(style) == "none");
  return style;
}

void clear_constant(ShapeStyle& style, const std::string& property) {
  if (property == "opacity_percent") style.opacity_percent = ShapeOpacity{};
  if (property == "x_percent") style.x_percent = ShapeX{};
  if (property == "y_percent") style.y_percent = ShapeY{};
}

bool is_background(const ShapeItem& shape) {
  const ShapeStyle& style = shape.style;
  return shape.shape.name() == "rectangle" && is_filled(style) && opacity_percent(style) == 100 &&
         rotation_degrees(style) == 0 && x_percent(style) == 0 && y_percent(style) == 0 &&
         reveal_of(style) == "none" && !shape.animations.value() && width_percent(style) >= 100 &&
         height_percent(style) >= 100;
}

}  // namespace editor
