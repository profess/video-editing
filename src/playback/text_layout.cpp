#include "playback/text_layout.hpp"

#include <algorithm>
#include <cmath>

#include "document/generic.hpp"
#include "document/text.hpp"
#include "document/text_style.hpp"
#include "playback/frames.hpp"

namespace editor {

std::vector<std::string> break_lines(const std::string& text, double max_width,
                                     const std::function<double(const std::string&)>& width_of) {
  const std::u32string all = decode_utf8(text);
  std::vector<std::string> lines;
  std::u32string line;
  std::u32string gap;  // white space that belongs to the line only if another word follows
  const auto finish = [&] {
    lines.push_back(encode_utf8(line));
    line.clear();
    gap.clear();
  };
  for (std::size_t i = 0; i < all.size();) {
    if (all[i] == U'\n') {
      finish();
      ++i;
    } else if (is_space(all[i])) {
      gap += all[i++];
    } else {
      std::size_t end = i;
      while (end < all.size() && !is_space(all[end])) ++end;
      const std::u32string word = all.substr(i, end - i);
      if (!line.empty() && width_of(encode_utf8(line + gap + word)) > max_width) finish();
      line += line.empty() ? word : gap + word;
      gap.clear();
      i = end;
    }
  }
  finish();
  return lines;
}

TextBox text_layout(const std::vector<LineMetrics>& lines, double line_advance,
                    const TextStyle& style, int canvas_width, int canvas_height) {
  constexpr double kPadding = 12;
  if (lines.empty()) return {};
  line_advance *= line_spacing_percent(style) / 100.0;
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
  top += y_percent(style) * canvas_height / 100.0;
  const double x = (canvas_width - width) / 2 + x_percent(style) * canvas_width / 100.0;
  const std::string align = align_of(style);
  const double before = align == "left" ? 0 : align == "center" ? 0.5 : 1;
  TextBox result{.rotation = static_cast<double>(rotation_degrees(style))};
  for (std::size_t i = 0; i < lines.size(); ++i) {
    result.lines.push_back({lines[i].text, x + (width - lines[i].width) * before,
                            top + lines.front().ascent + static_cast<double>(i) * line_advance});
  }
  if (raw(style.background)) {
    result.box = {x - kPadding, top - kPadding, width + 2 * kPadding, height + 2 * kPadding};
  }
  return result;
}

}  // namespace editor
