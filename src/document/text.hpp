// Text as characters (Unicode code points), where the web app's Python counts characters too.
#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace editor {

/// UTF-8 to code points. A byte that isn't valid UTF-8 becomes U+FFFD.
std::u32string decode_utf8(std::string_view text);
std::string encode_utf8(std::u32string_view characters);

/// Whitespace as Python's `str.strip` and `str.split` see it.
bool is_space(char32_t c);

/// Without whitespace at either end.
std::string strip(std::string_view text);

/// Lowercase, for letters of any script.
char32_t to_lower(char32_t c);
/// A letter or digit of any script, or an underscore.
bool is_word_character(char32_t c);

/// The parts between white space.
std::vector<std::string> split_words(std::string_view text);
/// The text before word number `word` and from it on, both without white space at the ends.
std::pair<std::string, std::string> split_at_word(std::string_view text, std::size_t word);

}  // namespace editor
