// Spoken and written text as words that can be compared.
#pragma once

#include <string>
#include <vector>

namespace editor {

/// Lowercase words without punctuation; apostrophes inside words are kept.
std::vector<std::u32string> normalize_tokens(const std::string& text);

/// How a filler is compared: "Hmmm," and "hm" are both "hm". Empty if there is not just one word.
std::u32string filler_spelling(const std::string& text);

/// Exactly one filler token, in any spelling ("Umm,", "Hmm.", "ah").
bool is_filler(const std::string& text);

/// Whether a language ("en", "ja") puts spaces between words.
bool is_spaced(const std::string& language);

}  // namespace editor
