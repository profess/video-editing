// What the optional fields of a shape's style mean. Nobody else unwraps them.
#pragma once

#include <optional>
#include <string>

#include "document/document.hpp"

namespace editor {

/// Of the middle, from the middle of the canvas.
double x_percent(const ShapeStyle& style);
double y_percent(const ShapeStyle& style);
double width_percent(const ShapeStyle& style);
double height_percent(const ShapeStyle& style);
int rotation_degrees(const ShapeStyle& style);
int opacity_percent(const ShapeStyle& style);
std::string color_of(const ShapeStyle& style);
/// Null: no gradient.
std::optional<std::string> second_color(const ShapeStyle& style);
int gradient_degrees(const ShapeStyle& style);
int corner_percent(const ShapeStyle& style);
double outline_percent(const ShapeStyle& style);
std::string outline_color(const ShapeStyle& style);
bool is_filled(const ShapeStyle& style);
std::string reveal_of(const ShapeStyle& style);

/// Without the values that are usual anyway, and with decimals of two places, as the document
/// stores it.
ShapeStyle normal(ShapeStyle style);

/// Removes the constant value of a property that gets keyframes.
void clear_constant(ShapeStyle& style, const std::string& property);

/// A plain rectangle over the whole canvas, which a title can stand on.
bool is_background(const ShapeItem& shape);

}  // namespace editor
