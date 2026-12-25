#include "planner/text_layout.hpp"

#include <algorithm>
#include <cmath>

#include "operations/support/params.hpp"
#include "planner/frames.hpp"

namespace editor {

TextBox text_layout(const std::vector<LineMetrics>& lines, double line_advance,
                    const TextStyle& style, int canvas_width, int canvas_height) {
  constexpr double kPadding = 12;
  if (lines.empty()) return {};
  const double width = std::ranges::max(lines, {}, &LineMetrics::width).width;
  const double height = lines.front().ascent +
                        static_cast<double>(lines.size() - 1) * line_advance + lines.back().descent;
  const std::string position = style.position.value().name();
  double top = 0;
  if (position == "top") {
    top = static_cast<double>(divide(8LL * canvas_height, 100));
  } else if (position == "center") {
    top = std::floor((canvas_height - height) / 2);
  } else {
    top = static_cast<double>(divide(92LL * canvas_height, 100)) - height;
  }
  const double x = (canvas_width - width) / 2;
  TextBox result;
  for (std::size_t i = 0; i < lines.size(); ++i) {
    result.lines.push_back(
        {lines[i].text, x, top + lines.front().ascent + static_cast<double>(i) * line_advance});
  }
  if (raw(style.background)) {
    result.box = {x - kPadding, top - kPadding, width + 2 * kPadding, height + 2 * kPadding};
  }
  return result;
}

}  // namespace editor
