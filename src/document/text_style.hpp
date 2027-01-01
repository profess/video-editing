// What the optional fields of a text's style mean. Nobody else unwraps them.
#pragma once

#include <optional>
#include <string>

#include "document/document.hpp"

namespace editor {

std::string font_name(const TextStyle& style);
bool is_bold(const TextStyle& style);
bool is_italic(const TextStyle& style);
std::string align_of(const TextStyle& style);
int x_percent(const TextStyle& style);
int y_percent(const TextStyle& style);
int rotation_degrees(const TextStyle& style);
int letter_spacing_percent(const TextStyle& style);
int line_spacing_percent(const TextStyle& style);
bool is_uppercase(const TextStyle& style);
int outline_percent(const TextStyle& style);
std::string outline_color(const TextStyle& style);
int shadow_percent(const TextStyle& style);
std::string box_color(const TextStyle& style);
int box_opacity_percent(const TextStyle& style);
int box_corner_percent(const TextStyle& style);
std::string enter_of(const TextStyle& style);
std::string leave_of(const TextStyle& style);
/// Null: lines are never broken.
std::optional<int> width_percent(const TextStyle& style);
/// Null: the word being said looks like the others.
std::optional<std::string> highlight_color(const TextStyle& style);
std::optional<std::string> highlight_box_color(const TextStyle& style);
bool has_highlight(const TextStyle& style);

/// Without the values that are usual anyway, as the document stores it.
TextStyle normal(TextStyle style);

/// Whether a text painted with one style can be shown for the other. Rotation and movements are
/// not painted.
bool same_paint(const TextStyle& a, const TextStyle& b);

}  // namespace editor
