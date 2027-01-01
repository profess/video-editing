// Makes two texts of one, between two words (plan 23 §4.5).
#include <cmath>
#include <cstdlib>

#include "document/text.hpp"
#include "operations/specs.hpp"
#include "operations/support/common.hpp"
#include "operations/support/make_spec.hpp"
#include "operations/support/text_common.hpp"

namespace editor {
namespace {

using rfl::Description;

constexpr const char* kOp = "split_text";

struct SplitTextParams {
  Description<"Id of the text to split.", std::string> text_id;
  Description<"Timeline time (ms) inside the text. Captions are split at the nearest word.", Ms>
      at_ms;
};

/// The word, other than the first one, that starts nearest to `at`.
std::size_t nearest_word(const std::vector<WordTime>& words, Ms at) {
  std::size_t best = 1;
  for (std::size_t i = 2; i < words.size(); ++i) {
    if (std::abs(words[i].start_ms - at) < std::abs(words[best].start_ms - at)) best = i;
  }
  return best;
}

/// The word, other than the first one, with `part` of the letters before it, or nearly.
std::size_t word_after(const std::vector<std::string>& words, double part) {
  std::size_t all = 0;
  for (const std::string& word : words) all += character_count(word);
  std::size_t best = 1;
  double least = 2;
  std::size_t before = 0;
  for (std::size_t i = 1; i < words.size(); ++i) {
    before += character_count(words[i - 1]);
    const double off = std::abs(static_cast<double>(before) / static_cast<double>(all) - part);
    if (off >= least) continue;
    least = off;
    best = i;
  }
  return best;
}

void split_times(TextItem& first, TextItem& second, std::size_t word, Ms cut) {
  if (!first.words.value()) return;
  const std::vector<WordTime> all = *first.words.value();
  const auto middle = all.begin() + static_cast<std::ptrdiff_t>(word);
  std::vector<WordTime> later(middle, all.end());
  for (WordTime& time : later) {
    time.start_ms -= cut;
    time.end_ms -= cut;
  }
  first.words = std::optional(std::vector<WordTime>(all.begin(), middle));
  second.words = std::optional(std::move(later));
}

CreatedIds split_text(ProjectDocument& document, const SplitTextParams& p,
                      const EditContext& context) {
  auto [track, item] = find_text(document, kOp, p.text_id.value());
  check_unlocked(kOp, track);
  const Ms at = p.at_ms.value() - item.timeline_start_ms;
  if (at <= 0 || at >= item.duration_ms) {
    throw OperationError(kOp, "cannot_split_text",
                         "at_ms must be inside the text (" +
                             std::to_string(item.timeline_start_ms) + "-" +
                             std::to_string(end_ms(item)) + ")",
                         "at_ms");
  }
  const std::vector<std::string> words = split_words(item.text);
  if (words.size() < 2) {
    throw OperationError(kOp, "cannot_split_text", "the text has only one word", "text_id");
  }
  const auto& times = item.words.value();
  const std::size_t word =
      times ? nearest_word(*times, at)
            : word_after(words, static_cast<double>(at) / static_cast<double>(item.duration_ms));
  const Ms cut = times ? (*times)[word].start_ms : at;
  check_min_duration(document, kOp, cut, "at_ms");
  check_min_duration(document, kOp, item.duration_ms - cut, "at_ms");

  TextItem second = item;
  second.id = context.new_id();
  std::tie(item.text, second.text) = split_at_word(item.text, word);
  second.timeline_start_ms += cut;
  second.duration_ms -= cut;
  item.duration_ms = cut;
  split_times(item, second, word, cut);
  item.style.value().leave = TextLeave{};
  second.style.value().enter = TextEnter{};
  if (std::optional<std::vector<Animation>> animations = second.animations.value()) {
    for (Animation& animation : *animations) {
      for (Keyframe& keyframe : animation.keyframes) keyframe.at_ms -= cut;
    }
    second.animations = std::move(animations);
  }
  CreatedIds created = {second.id};
  items_of(track)->push_back(std::move(second));
  return created;
}

}  // namespace

OperationSpec split_text_spec() {
  return edit_spec<SplitTextParams>(
      kOp,
      "Split a text or caption in two, one after the other, between two words. Returns the id of "
      "the second; the first keeps its id.",
      split_text);
}

}  // namespace editor
