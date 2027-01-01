// How a text comes in and goes out (plan 23 §4.3).
#pragma once

#include <optional>

#include "document/document.hpp"

namespace editor {

/// How far down a text that rises begins, as a part of the canvas height.
inline constexpr double kRise = 0.05;

struct TextMotion {
  double opacity = 1;
  double scale = 1;
  /// How much lower it is, as a part of the canvas height.
  double rise = 0;
  /// How many are shown, not counting white space. Absent: all.
  std::optional<int> letters;
  std::optional<int> words;
};

/// `at` in ms from the start of the text; below 0 counts as 0, because the first frame of a text
/// can begin a little before it.
TextMotion text_motion(const TextItem& item, double at);

/// The word that is said, or was said last. Null before the first one, and without word times.
std::optional<int> word_at(const TextItem& item, double at);

}  // namespace editor
