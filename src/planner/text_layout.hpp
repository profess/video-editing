// Where the lines of a text go (port of compositor/src/text.ts). The caller measures them.
#pragma once

#include <optional>
#include <string>
#include <vector>

#include "document/document.hpp"

namespace editor {

/// One measured line, in project pixels.
struct LineMetrics {
  std::string text;
  double width = 0;
  double ascent = 0;   // of the drawn letters above the baseline
  double descent = 0;  // and below it
};

struct TextBox {
  struct Line {
    std::string text;
    double x = 0;
    double baseline = 0;
  };
  struct Box {
    double x = 0;
    double y = 0;
    double width = 0;
    double height = 0;
  };
  std::vector<Line> lines;
  /// Behind the text, if it has a background.
  std::optional<Box> box;
};

/// The lines are left-aligned in a block that is centred horizontally. Lines are never wrapped.
TextBox text_layout(const std::vector<LineMetrics>& lines, double line_advance,
                    const TextStyle& style, int canvas_width, int canvas_height);

}  // namespace editor
