#include "document/text.hpp"

#include <xlocale.h>

#include <algorithm>
#include <array>
#include <cwctype>

namespace editor {
namespace {

constexpr char32_t kReplacement = 0xFFFD;

/// The number of bytes a UTF-8 sequence starting with `lead` has; 0 if none starts with it.
std::size_t sequence_length(unsigned char lead) {
  if (lead < 0x80) return 1;
  if (lead >= 0xC2 && lead < 0xE0) return 2;
  if (lead >= 0xE0 && lead < 0xF0) return 3;
  if (lead >= 0xF0 && lead < 0xF5) return 4;
  return 0;
}

bool is_encodable(char32_t c, std::size_t length) {
  constexpr std::array<char32_t, 5> smallest = {0, 0, 0x80, 0x800, 0x10000};
  return c >= smallest[length] && c <= 0x10FFFF && (c < 0xD800 || c > 0xDFFF);
}

locale_t text_locale() {
  static const locale_t locale = newlocale(LC_CTYPE_MASK, "en_US.UTF-8", nullptr);
  return locale;
}

}  // namespace

std::u32string decode_utf8(std::string_view text) {
  std::u32string out;
  out.reserve(text.size());
  for (std::size_t i = 0; i < text.size();) {
    const auto lead = static_cast<unsigned char>(text[i]);
    const std::size_t length = sequence_length(lead);
    char32_t c = length == 1 ? lead : lead & (0x7Fu >> length);
    bool valid = length > 0 && i + length <= text.size();
    for (std::size_t k = 1; valid && k < length; ++k) {
      const auto next = static_cast<unsigned char>(text[i + k]);
      valid = (next & 0xC0) == 0x80;
      c = (c << 6) | (next & 0x3Fu);
    }
    valid = valid && is_encodable(c, length);
    out.push_back(valid ? c : kReplacement);
    i += valid ? length : 1;
  }
  return out;
}

std::string encode_utf8(std::u32string_view characters) {
  std::string out;
  out.reserve(characters.size());
  const auto add = [&](char32_t byte) { out.push_back(static_cast<char>(byte)); };
  for (const char32_t c : characters) {
    if (c < 0x80) {
      add(c);
    } else if (c < 0x800) {
      add(0xC0 | (c >> 6));
      add(0x80 | (c & 0x3F));
    } else if (c < 0x10000) {
      add(0xE0 | (c >> 12));
      add(0x80 | ((c >> 6) & 0x3F));
      add(0x80 | (c & 0x3F));
    } else {
      add(0xF0 | (c >> 18));
      add(0x80 | ((c >> 12) & 0x3F));
      add(0x80 | ((c >> 6) & 0x3F));
      add(0x80 | (c & 0x3F));
    }
  }
  return out;
}

bool is_space(char32_t c) {
  constexpr std::array<char32_t, 9> others = {0x20,   0x85,   0xA0,   0x1680, 0x2028,
                                              0x2029, 0x202F, 0x205F, 0x3000};
  return (c >= 0x09 && c <= 0x0D) || (c >= 0x1C && c <= 0x1F) || (c >= 0x2000 && c <= 0x200A) ||
         std::ranges::find(others, c) != others.end();
}

std::string strip(std::string_view text) {
  const std::u32string characters = decode_utf8(text);
  std::u32string_view view = characters;
  while (!view.empty() && is_space(view.front())) view.remove_prefix(1);
  while (!view.empty() && is_space(view.back())) view.remove_suffix(1);
  return encode_utf8(view);
}

char32_t to_lower(char32_t c) {
  return static_cast<char32_t>(towlower_l(static_cast<wint_t>(c), text_locale()));
}

bool is_word_character(char32_t c) {
  return c == U'_' || iswalnum_l(static_cast<wint_t>(c), text_locale()) != 0;
}

std::vector<std::string> split_words(std::string_view text) {
  std::vector<std::u32string> words(1);
  for (const char32_t c : decode_utf8(text)) {
    if (!is_space(c)) {
      words.back() += c;
    } else if (!words.back().empty()) {
      words.emplace_back();
    }
  }
  if (words.back().empty()) words.pop_back();
  std::vector<std::string> result;
  result.reserve(words.size());
  for (const std::u32string& word : words) result.push_back(encode_utf8(word));
  return result;
}

std::pair<std::string, std::string> split_at_word(std::string_view text, std::size_t word) {
  const std::u32string characters = decode_utf8(text);
  std::size_t at = 0;
  std::size_t begun = 0;
  for (bool inside = false; at < characters.size(); ++at) {
    const bool letter = !is_space(characters[at]);
    if (letter && !inside && begun++ == word) break;
    inside = letter;
  }
  return {strip(encode_utf8(std::u32string_view(characters).substr(0, at))),
          strip(encode_utf8(std::u32string_view(characters).substr(at)))};
}

}  // namespace editor
