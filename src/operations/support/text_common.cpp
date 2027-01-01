#include "operations/support/text_common.hpp"

#include <algorithm>

#include "document/text.hpp"
#include "document/text_style.hpp"

namespace editor {
namespace {

constexpr std::size_t kMaxCharacters = 200;
constexpr std::ptrdiff_t kMaxLines = 3;

using Words = std::vector<WordTime>;

/// Every pair of a field of the patch and the one of the style that take the same values.
void same_fields(const FullStylePatch& patch, auto& style, const auto& each) {
  each(patch.font, style.font);
  each(patch.bold, style.bold);
  each(patch.italic, style.italic);
  each(patch.align, style.align);
  each(patch.x_percent, style.x_percent);
  each(patch.y_percent, style.y_percent);
  each(patch.rotation_degrees, style.rotation_degrees);
  each(patch.letter_spacing_percent, style.letter_spacing_percent);
  each(patch.line_spacing_percent, style.line_spacing_percent);
  each(patch.uppercase, style.uppercase);
  each(patch.outline_percent, style.outline_percent);
  each(patch.shadow_percent, style.shadow_percent);
  each(patch.box_color, style.box_color);
  each(patch.box_opacity_percent, style.box_opacity_percent);
  each(patch.box_corner_percent, style.box_corner_percent);
  each(patch.enter, style.enter);
  each(patch.leave, style.leave);
}

/// The times of the old words, spread over the new ones by their number of letters.
Words spread(const Words& old, const std::vector<std::string>& words) {
  const Ms start = old.front().start_ms;
  const Ms span = old.back().end_ms - start;
  std::size_t letters = 0;
  for (const std::string& word : words) letters += character_count(word);
  Words times;
  std::size_t before = 0;
  const auto at = [&] { return start + span * static_cast<Ms>(before) / static_cast<Ms>(letters); };
  for (const std::string& word : words) {
    const Ms from = at();
    before += character_count(word);
    times.push_back({from, at()});
  }
  return times;
}

}  // namespace

bool TextStylePatch::empty() const {
  return !font_size.value() && !color.value() && !position.value() && !background.value();
}

void TextStylePatch::apply_to(TextStyle& style) const {
  if (const auto& value = font_size.value()) style.font_size = FontSize(*value);
  if (const auto& value = color.value()) style.color = TextColor(*value);
  if (const auto& value = position.value()) style.position = *value;
  if (const auto& value = background.value()) style.background = Background(*value);
}

bool FullStylePatch::empty() const {
  bool any = font_size.value() || color.value() || position || background.value() ||
             width_percent.value() || outline_color.value() || highlight_color.value() ||
             highlight_box_color.value();
  TextStyle unused;
  same_fields(*this, unused,
              [&](const auto& given, const auto&) { any = any || given.value().has_value(); });
  return !any;
}

void FullStylePatch::check(const std::string& op) const {
  const auto& width = width_percent.value();
  if (!width || width->value() == 0 || width->value() >= 10) return;
  throw OperationError(op, "value_out_of_range", "width_percent must be 0 or from 10 to 100",
                       "style.width_percent");
}

void FullStylePatch::apply_to(TextStyle& style) const {
  TextStylePatch first;
  first.font_size = font_size.value();
  first.color = color.value();
  first.position = position;
  first.background = background.value();
  first.apply_to(style);
  same_fields(*this, style, [](const auto& given, auto& field) {
    if (given.value()) field = given;
  });
  if (const auto& width = width_percent.value()) {
    style.width_percent =
        width->value() == 0 ? TextWidth{} : TextWidth(IntBetween<10, 100>(width->value()));
  }
  if (const auto& color = outline_color.value()) {
    style.outline_color = color;
    // A colour for an outline that isn't there would change nothing that is seen.
    if (!outline_percent.value() && editor::outline_percent(style) == 0) {
      style.outline_percent = IntBetween<0, 30>(8);
    }
  }
  const auto set_color = [](const std::optional<ColorOrNone>& given, auto& field) {
    if (!given) return;
    field =
        given->value() == "none" ? std::optional<Color>() : std::optional(Color(given->value()));
  };
  set_color(highlight_color.value(), style.highlight_color);
  set_color(highlight_box_color.value(), style.highlight_box_color);
  style = normal(std::move(style));
}

void check_text(const std::string& op, const std::string& text, const std::string& field) {
  if (strip(text).empty()) throw OperationError(op, "text_empty", "text must not be empty", field);
  if (character_count(text) > kMaxCharacters ||
      std::count(text.begin(), text.end(), '\n') >= kMaxLines) {
    throw OperationError(op, "text_too_long",
                         "text must be at most " + std::to_string(kMaxCharacters) +
                             " characters and " + std::to_string(kMaxLines) + " lines",
                         field);
  }
}

void check_not_captions(const std::string& op, const Track& track) {
  if (!is_caption_track(track)) return;
  throw OperationError(op, "caption_track",
                       "track '" + track_name(track) +
                           "' is only for captions, and they stay on it; to add captions use "
                           "add_captions with mode add",
                       "track_id");
}

void limit_words(TextItem& item) {
  if (!item.words.value()) return;
  Words words = *item.words.value();
  Ms earliest = 0;
  for (WordTime& word : words) {
    word.start_ms = std::max(word.start_ms, earliest);
    word.end_ms = std::max(word.end_ms, word.start_ms + 1);
    earliest = word.end_ms;
  }
  Ms latest = item.duration_ms;
  for (auto word = words.rbegin(); word != words.rend(); ++word) {
    word->end_ms = std::min(word->end_ms, latest);
    word->start_ms = std::min(word->start_ms, word->end_ms - 1);
    latest = word->start_ms;
  }
  item.words = latest < 0 ? std::optional<Words>() : std::optional(std::move(words));
}

void fit_words(TextItem& item, const TextItem& before) {
  if (!item.words.value()) return;
  Words times = *item.words.value();
  const std::vector<std::string> words = split_words(item.text);
  if (words.size() != times.size()) times = spread(times, words);
  if (end_ms(item) == end_ms(before)) {  // its start was trimmed: the words stay where they are
    const Ms by = before.timeline_start_ms - item.timeline_start_ms;
    for (WordTime& word : times) {
      word.start_ms += by;
      word.end_ms += by;
    }
  }
  item.words = std::optional(std::move(times));
  limit_words(item);
}

}  // namespace editor
