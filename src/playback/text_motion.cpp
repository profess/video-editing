#include "playback/text_motion.hpp"

#include <algorithm>
#include <cmath>
#include <string>

#include "document/text.hpp"
#include "document/text_style.hpp"

namespace editor {
namespace {

constexpr double kLengthMs = 250;
constexpr double kMsPerLetter = 40;
/// `type` and `words` are done after this part of the text's time at the latest.
constexpr double kWritten = 0.6;

/// One movement, `p` of the way in; the way out is the same backwards.
void apply(TextMotion& motion, const std::string& name, double p) {
  if (name == "fade") {
    motion.opacity *= p;
  } else if (name == "pop") {
    const double b = 1 + 2.70158 * std::pow(p - 1, 3) + 1.70158 * std::pow(p - 1, 2);
    motion.scale *= 0.5 + 0.5 * b;
    motion.opacity *= std::min(1.0, 3 * p);
  } else if (name == "rise") {
    motion.rise += std::pow(1 - p, 2) * kRise;
    motion.opacity *= p;
  }
}

int letter_count(const std::string& text) {
  return static_cast<int>(
      std::ranges::count_if(decode_utf8(text), [](char32_t c) { return !is_space(c); }));
}

int letters_at(const TextItem& item, double at) {
  const int all = letter_count(item.text);
  const double length =
      std::min(kMsPerLetter * all, kWritten * static_cast<double>(item.duration_ms));
  return std::clamp(static_cast<int>(std::ceil(all * at / length)), 1, all);
}

int words_at(const TextItem& item, double at) {
  if (item.words.value()) return word_at(item, at).value_or(0) + 1;
  const auto all = static_cast<int>(split_words(item.text).size());
  const double length = kWritten * static_cast<double>(item.duration_ms);
  return std::clamp(static_cast<int>(std::floor(all * at / length)) + 1, 1, all);
}

}  // namespace

std::optional<int> word_at(const TextItem& item, double at) {
  const auto& words = item.words.value();
  if (!words) return std::nullopt;
  at = std::max(at, 0.0);
  const auto next = std::ranges::find_if(
      *words, [&](const WordTime& word) { return static_cast<double>(word.start_ms) > at; });
  if (next == words->begin()) return std::nullopt;
  return static_cast<int>(next - words->begin()) - 1;
}

TextMotion text_motion(const TextItem& item, double at) {
  const TextStyle& style = item.style.value();
  at = std::max(at, 0.0);
  const auto duration = static_cast<double>(item.duration_ms);
  const double length = std::min(kLengthMs, duration / 2);
  TextMotion motion;
  const std::string enter = enter_of(style);
  apply(motion, enter, std::clamp(at / length, 0.0, 1.0));
  apply(motion, leave_of(style), std::clamp((duration - at) / length, 0.0, 1.0));
  if (enter == "type") motion.letters = letters_at(item, at);
  if (enter == "words") motion.words = words_at(item, at);
  return motion;
}

}  // namespace editor
