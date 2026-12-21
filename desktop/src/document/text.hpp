// Text as characters (Unicode code points), where the web app's Python counts characters too.
#pragma once

#include <cstddef>
#include <string>
#include <string_view>

namespace editor {

/// UTF-8 to code points. A byte that isn't valid UTF-8 becomes U+FFFD.
std::u32string decode_utf8(std::string_view text);
std::string encode_utf8(std::u32string_view characters);

/// Whitespace as Python's `str.strip` and `str.split` see it.
bool is_space(char32_t c);

/// Without whitespace at either end.
std::string strip(std::string_view text);

}  // namespace editor
