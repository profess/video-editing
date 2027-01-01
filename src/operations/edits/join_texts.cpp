// Makes one text of several on a track, as the opposite of split_text (plan 23 §4.5).
#include <algorithm>

#include "operations/specs.hpp"
#include "operations/support/common.hpp"
#include "operations/support/make_spec.hpp"
#include "operations/support/text_common.hpp"

namespace editor {
namespace {

using rfl::Description;

constexpr const char* kOp = "join_texts";

struct JoinTextsParams {
  using Ids = rfl::Validator<std::vector<std::string>,
                             rfl::Size<rfl::AllOf<rfl::Minimum<2>, rfl::Maximum<20>>>>;
  Description<"Ids of the texts, all on one track.", Ids> text_ids =
      Ids(std::vector<std::string>(2));
};

/// The times of all words from the start of the first text. Null if a text has none, or if there
/// is no time left for a word because the texts overlap.
std::optional<std::vector<WordTime>> joined_words(const std::vector<TextItem>& texts) {
  std::vector<WordTime> all;
  Ms before = 0;
  for (const TextItem& text : texts) {
    if (!text.words.value()) return std::nullopt;
    const Ms shift = text.timeline_start_ms - texts.front().timeline_start_ms;
    for (const WordTime& word : *text.words.value()) {
      const WordTime moved{std::max(word.start_ms + shift, before), word.end_ms + shift};
      if (moved.end_ms <= moved.start_ms) return std::nullopt;
      before = moved.end_ms;
      all.push_back(moved);
    }
  }
  return all;
}

CreatedIds join_texts(ProjectDocument& document, const JoinTextsParams& p, const EditContext&) {
  const std::vector<std::string>& ids = raw(p.text_ids);
  Track* track = nullptr;
  for (std::size_t i = 0; i < ids.size(); ++i) {
    const std::string field = "text_ids." + std::to_string(i);
    try {
      Track& found = find_text(document, kOp, ids[i]).track;
      if (track && track != &found) {
        throw OperationError(kOp, "track_kind_mismatch", "the texts must be on the same track");
      }
      track = &found;
    } catch (const OperationError& error) {
      throw OperationError(kOp, error.rule, error.what(), field);
    }
  }
  check_unlocked(kOp, *track);
  std::vector<TextItem>& items = *items_of(*track);
  std::vector<TextItem> texts;  // in order of time, as the track is
  std::ranges::copy_if(items, std::back_inserter(texts), [&](const TextItem& item) {
    return std::ranges::find(ids, item.id) != ids.end();
  });
  if (texts.size() < 2) {
    throw OperationError(kOp, "params_invalid", "give at least two different texts", "text_ids");
  }
  for (const TextItem& other : items) {
    if (other.timeline_start_ms <= texts.front().timeline_start_ms ||
        other.timeline_start_ms >= texts.back().timeline_start_ms ||
        std::ranges::find(ids, other.id) != ids.end()) {
      continue;
    }
    throw OperationError(kOp, "texts_between", "text " + other.id + " starts between them",
                         "text_ids");
  }

  TextItem joined = texts.front();
  Ms end = end_ms(joined);
  for (auto next = texts.begin() + 1; next != texts.end(); ++next) {
    joined.text += " " + next->text;
    end = std::max(end, end_ms(*next));
  }
  check_text(kOp, joined.text, "text_ids");
  joined.duration_ms = end - joined.timeline_start_ms;
  joined.words = joined_words(texts);
  std::erase_if(items,
                [&](const TextItem& item) { return std::ranges::find(ids, item.id) != ids.end(); });
  items.push_back(std::move(joined));
  return {};
}

}  // namespace

OperationSpec join_texts_spec() {
  return edit_spec<JoinTextsParams>(
      kOp,
      "Make one text or caption of several that follow each other on a track. It keeps the id and "
      "the look of the first.",
      join_texts);
}

}  // namespace editor
