#include "operations/text_common.hpp"

#include <algorithm>
#include <array>
#include <cstdint>

namespace editor {
namespace {

constexpr std::size_t kMaxCharacters = 200;
constexpr std::ptrdiff_t kMaxLines = 3;

/// Whitespace as Python's `str.strip` sees it.
bool is_space(std::uint32_t c) {
  constexpr std::array<std::uint32_t, 9> others = {0x20,   0x85,   0xA0,   0x1680, 0x2028,
                                                   0x2029, 0x202F, 0x205F, 0x3000};
  return (c >= 0x09 && c <= 0x0D) || (c >= 0x1C && c <= 0x1F) || (c >= 0x2000 && c <= 0x200A) ||
         std::find(others.begin(), others.end(), c) != others.end();
}

bool is_blank(const std::string& text) {
  for (std::size_t i = 0; i < text.size();) {
    const auto lead = static_cast<unsigned char>(text[i]);
    const std::size_t length = lead < 0x80 ? 1 : lead < 0xE0 ? 2 : lead < 0xF0 ? 3 : 4;
    std::uint32_t code = length == 1 ? lead : lead & (0x7Fu >> length);
    for (std::size_t k = 1; k < length && i + k < text.size(); ++k) {
      code = (code << 6) | (static_cast<unsigned char>(text[i + k]) & 0x3Fu);
    }
    if (!is_space(code)) return false;
    i += length;
  }
  return true;
}

}  // namespace

bool TextStylePatch::empty() const {
  return !font_size.value() && !color.value() && !position.value() && !background.value();
}

void TextStylePatch::apply_to(TextStyle& style) const {
  if (const auto& value = font_size.value()) style.font_size = FontSize(*value);
  if (const auto& value = color.value()) style.color = TextColor(*value);
  if (const auto& value = position.value()) style.position = *value;
  if (const auto& value = background.value()) style.background = Background(*value);
}

void check_text(const std::string& op, const std::string& text) {
  if (is_blank(text)) throw OperationError(op, "text_empty", "text must not be empty", "text");
  if (character_count(text) > kMaxCharacters ||
      std::count(text.begin(), text.end(), '\n') >= kMaxLines) {
    throw OperationError(op, "text_too_long",
                         "text must be at most " + std::to_string(kMaxCharacters) +
                             " characters and " + std::to_string(kMaxLines) + " lines",
                         "text");
  }
}

}  // namespace editor
