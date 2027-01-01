// Where the lines of a text go. The caller measures them.
#pragma once

#include <functional>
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
  /// Degrees clockwise, for the whole text.
  double rotation = 0;
};

/// The text with a line break before each word that would make its line wider than `max_width`. A
/// word that is too wide alone stays whole, and the text's own line breaks stay.
std::vector<std::string> break_lines(const std::string& text, double max_width,
                                     const std::function<double(const std::string&)>& width_of);

/// The block is centred horizontally and moved by the style; its lines are aligned within it.
TextBox text_layout(const std::vector<LineMetrics>& lines, double line_advance,
                    const TextStyle& style, int canvas_width, int canvas_height);

}  // namespace editor
