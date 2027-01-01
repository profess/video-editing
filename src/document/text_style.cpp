#include "document/text_style.hpp"

#include "document/generic.hpp"

namespace editor {
namespace {

std::optional<std::string> given(const std::optional<Color>& color) {
  return color ? std::optional(color->value()) : std::nullopt;
}

std::string upper(std::string color) {
  for (char& c : color) c = c >= 'a' && c <= 'f' ? static_cast<char>(c - 'a' + 'A') : c;
  return color;
}

/// Removes the value of an optional field if it is the usual one.
template <class Field>
void drop(Field& field, bool usual) {
  if (usual) field = Field{};
}

}  // namespace

std::string font_name(const TextStyle& style) {
  const auto& value = style.font.value();
  return value ? value->name() : "dejavu_sans";
}

bool is_bold(const TextStyle& style) { return style.bold.value().value_or(false); }

bool is_italic(const TextStyle& style) { return style.italic.value().value_or(false); }

std::string align_of(const TextStyle& style) {
  const auto& value = style.align.value();
  return value ? value->name() : "left";
}

int x_percent(const TextStyle& style) {
  const auto& value = style.x_percent.value();
  return value ? value->value() : 0;
}

int y_percent(const TextStyle& style) {
  const auto& value = style.y_percent.value();
  return value ? value->value() : 0;
}

int rotation_degrees(const TextStyle& style) {
  const auto& value = style.rotation_degrees.value();
  return value ? value->value() : 0;
}

int letter_spacing_percent(const TextStyle& style) {
  const auto& value = style.letter_spacing_percent.value();
  return value ? value->value() : 0;
}

int line_spacing_percent(const TextStyle& style) {
  const auto& value = style.line_spacing_percent.value();
  return value ? value->value() : 100;
}

bool is_uppercase(const TextStyle& style) { return style.uppercase.value().value_or(false); }

int outline_percent(const TextStyle& style) {
  const auto& value = style.outline_percent.value();
  return value ? value->value() : 0;
}

std::string outline_color(const TextStyle& style) {
  return given(style.outline_color.value()).value_or("#000000");
}

int shadow_percent(const TextStyle& style) {
  const auto& value = style.shadow_percent.value();
  return value ? value->value() : 0;
}

std::string box_color(const TextStyle& style) {
  return given(style.box_color.value()).value_or("#000000");
}

int box_opacity_percent(const TextStyle& style) {
  const auto& value = style.box_opacity_percent.value();
  return value ? value->value() : 50;
}

int box_corner_percent(const TextStyle& style) {
  const auto& value = style.box_corner_percent.value();
  return value ? value->value() : 0;
}

std::string enter_of(const TextStyle& style) {
  const auto& value = style.enter.value();
  return value ? value->name() : "none";
}

std::string leave_of(const TextStyle& style) {
  const auto& value = style.leave.value();
  return value ? value->name() : "none";
}

std::optional<int> width_percent(const TextStyle& style) {
  const auto& value = style.width_percent.value();
  return value ? std::optional(value->value()) : std::nullopt;
}

std::optional<std::string> highlight_color(const TextStyle& style) {
  return given(style.highlight_color.value());
}

std::optional<std::string> highlight_box_color(const TextStyle& style) {
  return given(style.highlight_box_color.value());
}

bool has_highlight(const TextStyle& style) {
  return style.highlight_color.value() || style.highlight_box_color.value();
}

TextStyle normal(TextStyle style) {
  drop(style.font, font_name(style) == "dejavu_sans");
  drop(style.bold, !is_bold(style));
  drop(style.italic, !is_italic(style));
  drop(style.align, align_of(style) == "left");
  drop(style.x_percent, x_percent(style) == 0);
  drop(style.y_percent, y_percent(style) == 0);
  drop(style.rotation_degrees, rotation_degrees(style) == 0);
  drop(style.letter_spacing_percent, letter_spacing_percent(style) == 0);
  drop(style.line_spacing_percent, line_spacing_percent(style) == 100);
  drop(style.uppercase, !is_uppercase(style));
  drop(style.outline_percent, outline_percent(style) == 0);
  drop(style.outline_color, upper(outline_color(style)) == "#000000");
  drop(style.shadow_percent, shadow_percent(style) == 0);
  drop(style.box_color, upper(box_color(style)) == "#000000");
  drop(style.box_opacity_percent, box_opacity_percent(style) == 50);
  drop(style.box_corner_percent, box_corner_percent(style) == 0);
  drop(style.enter, enter_of(style) == "none");
  drop(style.leave, leave_of(style) == "none");
  return style;
}

bool same_paint(const TextStyle& a, const TextStyle& b) {
  return raw(a.font_size) == raw(b.font_size) && raw(a.color) == raw(b.color) &&
         a.position.value().value() == b.position.value().value() &&
         raw(a.background) == raw(b.background) && font_name(a) == font_name(b) &&
         is_bold(a) == is_bold(b) && is_italic(a) == is_italic(b) && align_of(a) == align_of(b) &&
         x_percent(a) == x_percent(b) && y_percent(a) == y_percent(b) &&
         letter_spacing_percent(a) == letter_spacing_percent(b) &&
         line_spacing_percent(a) == line_spacing_percent(b) && is_uppercase(a) == is_uppercase(b) &&
         outline_percent(a) == outline_percent(b) && outline_color(a) == outline_color(b) &&
         shadow_percent(a) == shadow_percent(b) && box_color(a) == box_color(b) &&
         box_opacity_percent(a) == box_opacity_percent(b) &&
         box_corner_percent(a) == box_corner_percent(b) && width_percent(a) == width_percent(b) &&
         highlight_color(a) == highlight_color(b) &&
         highlight_box_color(a) == highlight_box_color(b);
}

}  // namespace editor
