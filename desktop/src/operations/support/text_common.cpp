#include "operations/support/text_common.hpp"

#include <algorithm>

#include "document/text.hpp"

namespace editor {
namespace {

constexpr std::size_t kMaxCharacters = 200;
constexpr std::ptrdiff_t kMaxLines = 3;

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
  if (strip(text).empty()) throw OperationError(op, "text_empty", "text must not be empty", "text");
  if (character_count(text) > kMaxCharacters ||
      std::count(text.begin(), text.end(), '\n') >= kMaxLines) {
    throw OperationError(op, "text_too_long",
                         "text must be at most " + std::to_string(kMaxCharacters) +
                             " characters and " + std::to_string(kMaxLines) + " lines",
                         "text");
  }
}

}  // namespace editor
