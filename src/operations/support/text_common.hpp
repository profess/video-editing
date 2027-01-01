// Shared pieces of the text operations: the style patches, text validation, and word times.
#pragma once

#include <optional>
#include <string>

#include "operations/operation.hpp"

namespace editor {

/// Style fields to set; omitted fields keep their current (or default) value. The patch of
/// `add_text` and `update_text`: `FullStylePatch` costs too many tokens to be there as well.
struct TextStylePatch {
  rfl::Description<"Pixels at project height.", std::optional<IntBetween<8, 400>>> font_size;
  rfl::Description<"#RRGGBB", std::optional<Color>> color;
  rfl::Description<"top, center, or bottom.", std::optional<TextPosition>> position;
  rfl::Description<"Semi-transparent box behind text.", std::optional<bool>> background;

  bool empty() const;
  void apply_to(TextStyle& style) const;
};

/// All fields of a style. Null leaves a field as it is.
struct FullStylePatch {
  using ColorOrNone = rfl::Pattern<R"(^(#[0-9A-Fa-f]{6}|none)$)", "ColorOrNone">;

  rfl::Description<"Pixels at project height.", std::optional<IntBetween<8, 400>>> font_size;
  rfl::Description<"#RRGGBB", std::optional<Color>> color;
  std::optional<TextPosition> position;
  rfl::Description<"Box behind the text.", std::optional<bool>> background;
  TextFont font;
  TextBold bold;
  TextItalic italic;
  TextAlign align;
  TextX x_percent;
  TextY y_percent;
  rfl::Description<
      "Lines are broken at this part of the video's width, 10 to 100. 0: never (default).",
      std::optional<IntBetween<0, 100>>>
      width_percent;
  TextRotation rotation_degrees;
  LetterSpacing letter_spacing_percent;
  LineSpacing line_spacing_percent;
  TextUppercase uppercase;
  OutlinePercent outline_percent;
  rfl::Description<"#RRGGBB; gives a text without an outline one of 8 percent.",
                   std::optional<Color>>
      outline_color;
  ShadowPercent shadow_percent;
  BoxColor box_color;
  BoxOpacity box_opacity_percent;
  BoxCorner box_corner_percent;
  rfl::Description<"Colour of the word being said, in captions; \"none\" removes it.",
                   std::optional<ColorOrNone>>
      highlight_color;
  rfl::Description<"Box behind the word being said; \"none\" removes it.",
                   std::optional<ColorOrNone>>
      highlight_box_color;
  TextEnter enter;
  TextLeave leave;

  bool empty() const;
  /// Refuses what the schema can't: a width between 1 and 9.
  void check(const std::string& op) const;
  /// The result is `normal`.
  void apply_to(TextStyle& style) const;
};

/// Rejects empty text and text over 200 characters or 3 lines.
void check_text(const std::string& op, const std::string& text, const std::string& field = "text");

/// Refuses to put a text on the caption track, or to take one from it.
void check_not_captions(const std::string& op, const Track& track);

/// Makes the word times fit a text that was `before`: its words, start or length have changed.
void fit_words(TextItem& item, const TextItem& before);
/// Limits the times to the text's length; removes them if there isn't room for all words.
void limit_words(TextItem& item);

}  // namespace editor
