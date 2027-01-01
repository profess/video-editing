#include "footage/tokens.hpp"

#include <algorithm>
#include <array>
#include <set>
#include <string_view>

#include "document/text.hpp"

namespace editor {

std::vector<std::u32string> normalize_tokens(const std::string& text) {
  std::vector<std::u32string> tokens(1);
  for (const char32_t c : decode_utf8(text)) {
    const char32_t lower = to_lower(c);
    if (is_word_character(lower) || lower == U'\'') {
      tokens.back() += lower;
    } else if (!tokens.back().empty()) {
      tokens.emplace_back();
    }
  }
  for (std::u32string& token : tokens) {
    const std::size_t first = token.find_first_not_of(U'\'');
    token = first == std::u32string::npos
                ? std::u32string()
                : token.substr(first, token.find_last_not_of(U'\'') - first + 1);
  }
  std::erase_if(tokens, [](const std::u32string& token) { return token.empty(); });
  return tokens;
}

std::u32string filler_spelling(const std::string& text) {
  std::vector<std::u32string> tokens = normalize_tokens(text);
  if (tokens.size() != 1) return {};
  std::u32string& token = tokens.front();
  const auto repeated = std::ranges::unique(token);
  token.erase(repeated.begin(), repeated.end());
  return token;
}

bool is_filler(const std::string& text) {
  static const std::set<std::u32string> fillers = {U"um",  U"uh", U"uhm", U"ah", U"er",
                                                   U"erm", U"hm", U"m",   U"mhm"};
  return fillers.contains(filler_spelling(text));
}

bool is_spaced(const std::string& language) {
  constexpr std::array<std::string_view, 6> unspaced = {"zh", "ja", "th", "lo", "my", "yue"};
  return std::ranges::find(unspaced, language) == unspaced.end();
}

}  // namespace editor
