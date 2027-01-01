// Finds words in texts and captions, and replaces them (plan 23 §4.5).
#include <algorithm>

#include "document/text.hpp"
#include "operations/specs.hpp"
#include "operations/support/common.hpp"
#include "operations/support/make_spec.hpp"
#include "operations/support/text_common.hpp"

namespace editor {
namespace {

using rfl::DefaultVal;
using rfl::Description;
using rfl::Generic;

constexpr const char* kOp = "replace_in_texts";

std::u32string lower(std::u32string text) {
  for (char32_t& c : text) c = to_lower(c);
  return text;
}

struct ReplaceInTextsParams {
  using Find = rfl::Validator<std::string, Characters<1, 200>>;
  Description<"What to look for.", Find> find = Find("?");
  Description<"What to put there; empty removes it.", std::string> replace;
  Description<"Only on this track. Default: all texts and captions.", std::optional<std::string>>
      track_id;
  using WholeWords = Description<"Not inside longer words.", bool>;
  DefaultVal<WholeWords> whole_words = WholeWords(true);
  DefaultVal<Description<"Only with the same capitals.", bool>> match_case;
};

/// Null if nothing was found.
std::optional<std::string> replaced(const std::string& text, const ReplaceInTextsParams& p) {
  const std::u32string all = decode_utf8(text);
  std::u32string wanted = decode_utf8(raw(p.find));
  std::u32string searched = all;
  if (!raw(p.match_case)) {
    wanted = lower(std::move(wanted));
    searched = lower(std::move(searched));
  }
  const std::u32string given = decode_utf8(p.replace.value());
  // The ends count only where what is looked for has a letter: "Dr." may be followed by one.
  const auto inside_word = [&](std::size_t at) {
    return at > 0 && at < all.size() && is_word_character(all[at - 1]) &&
           is_word_character(all[at]);
  };
  std::u32string out;
  std::size_t from = 0;
  bool any = false;
  for (std::size_t at = searched.find(wanted); at != std::u32string::npos;) {
    const std::size_t end = at + wanted.size();
    if (raw(p.whole_words) && (inside_word(at) || inside_word(end))) {
      at = searched.find(wanted, at + 1);
      continue;
    }
    any = true;
    out += all.substr(from, at - from) + given;
    from = end;
    // One of the two spaces around a removed word goes too.
    if (given.empty() && from < all.size() && is_space(all[from]) &&
        (out.empty() || is_space(out.back()))) {
      ++from;
    }
    at = searched.find(wanted, from);
  }
  if (!any) return std::nullopt;
  return encode_utf8(out + all.substr(from));
}

CreatedIds replace_in_texts(ProjectDocument& document, const ReplaceInTextsParams& p,
                            const EditContext&) {
  const std::optional<std::string>& only = p.track_id.value();
  if (only) overlay_track_for(document, kOp, only);
  bool any_change = false;
  for (Track& track : document.tracks) {
    std::vector<TextItem>* items = items_of(track);
    if (!items || (only && track_id(track) != *only)) continue;
    for (TextItem& item : *items) {
      const std::optional<std::string> text = replaced(item.text, p);
      if (!text || *text == item.text) continue;
      check_unlocked(kOp, track);
      any_change = true;
      const TextItem before = item;
      item.text = strip(*text);
      if (item.text.empty()) continue;  // deleted below
      check_text(kOp, item.text, "replace");
      fit_words(item, before);
    }
    std::erase_if(*items, [](const TextItem& item) { return item.text.empty(); });
  }
  if (!any_change) {
    throw OperationError(kOp, "nothing_to_change", "no text has “" + raw(p.find) + "”", "find");
  }
  return {};
}

struct FindTextsParams {
  Description<"Only texts with this in them.", std::optional<std::string>> find;
  Description<"Only this overlay track.", std::optional<std::string>> track_id;
  Description<"Only texts seen after this time (ms).", std::optional<Ms>> start_ms;
  Description<"Only texts seen before this time (ms).", std::optional<Ms>> end_ms;
  using Limit = Description<"How many at most.", IntBetween<1, 200>>;
  DefaultVal<Limit> limit = Limit(IntBetween<1, 200>(50));
};

Generic find_texts(const ProjectDocument& document, const FindTextsParams& p, const EditContext&) {
  const auto& only = p.track_id.value();
  if (only) {
    const Track* track = find_track(document, *only);
    if (!track) {
      throw OperationError("find_texts", "track_not_found", "no track with id " + *only,
                           "track_id");
    }
    if (!is_overlay(*track)) {
      throw OperationError("find_texts", "track_kind_mismatch", "texts are on overlay tracks",
                           "track_id");
    }
  }
  const std::u32string wanted = lower(decode_utf8(p.find.value().value_or("")));
  std::vector<std::pair<const TextItem*, const std::string*>> found;
  for (const Track& track : document.tracks) {
    const std::vector<TextItem>* items = items_of(track);
    if (!items || (only && track_id(track) != *only)) continue;
    for (const TextItem& item : *items) {
      if (p.start_ms.value() && end_ms(item) <= *p.start_ms.value()) continue;
      if (p.end_ms.value() && item.timeline_start_ms >= *p.end_ms.value()) continue;
      if (lower(decode_utf8(item.text)).find(wanted) == std::u32string::npos) continue;
      found.emplace_back(&item, &track_id(track));
    }
  }
  std::ranges::stable_sort(found, {},
                           [](const auto& entry) { return entry.first->timeline_start_ms; });
  Generic::Array texts;
  const auto limit = static_cast<std::size_t>(raw(p.limit));
  for (std::size_t i = 0; i < std::min(found.size(), limit); ++i) {
    const auto& [item, track] = found[i];
    texts.push_back(object({{"text_id", item->id},
                            {"track_id", *track},
                            {"start_ms", item->timeline_start_ms},
                            {"duration_ms", item->duration_ms},
                            {"text", item->text}}));
  }
  return object({{"texts", texts}, {"total", static_cast<std::int64_t>(found.size())}});
}

}  // namespace

OperationSpec replace_in_texts_spec() {
  return edit_spec<ReplaceInTextsParams>(
      kOp,
      "Replace a word or phrase in all texts and captions, for example a name that the captions "
      "spell wrong. A text with nothing left is deleted.",
      replace_in_texts);
}

OperationSpec find_texts_spec() {
  return read_spec<FindTextsParams>(
      "find_texts",
      "List texts and captions in order of time, with ids, times and how many there are in all. "
      "For more than 200, go on with start_ms.",
      find_texts);
}

}  // namespace editor
