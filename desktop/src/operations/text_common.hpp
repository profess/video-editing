// Shared pieces of the text operations: the style patch and text validation.
#pragma once

#include <optional>
#include <string>

#include "operations/operation.hpp"

namespace editor {

/// Style fields to set; omitted fields keep their current (or default) value.
struct TextStylePatch {
  rfl::Description<"Pixels at project height.", std::optional<IntBetween<8, 400>>> font_size;
  rfl::Description<"#RRGGBB", std::optional<Color>> color;
  rfl::Description<"top, center, or bottom.", std::optional<TextPosition>> position;
  rfl::Description<"Semi-transparent box behind text.", std::optional<bool>> background;

  bool empty() const;
  void apply_to(TextStyle& style) const;
};

/// Rejects empty text and text over 200 characters or 3 lines.
void check_text(const std::string& op, const std::string& text);

}  // namespace editor
