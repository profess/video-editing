// Puts the spoken words on the picture, as texts on a track of their own (plan 23 §4.5).
#include <algorithm>

#include "document/text.hpp"
#include "operations/edits/tracks.hpp"
#include "operations/specs.hpp"
#include "operations/support/common.hpp"
#include "operations/support/make_spec.hpp"
#include "operations/support/text_common.hpp"

namespace editor {
namespace {

using rfl::DefaultVal;
using rfl::Description;

constexpr const char* kOp = "add_captions";

struct CaptionParams {
  std::string text;
  Description<"On the timeline (ms).", Ms> start_ms;
  Ms duration_ms;
  Description<"When each word is said, in ms from start_ms; one for each word of text.",
              std::optional<std::vector<WordTime>>>
      words;
};

struct AddCaptionsParams {
  using Captions = rfl::Validator<std::vector<CaptionParams>,
                                  rfl::Size<rfl::AllOf<rfl::Minimum<1>, rfl::Maximum<500>>>>;
  Captions captions = Captions(std::vector<CaptionParams>(1));
  DefaultVal<Description<"How they all look.", FullStylePatch>> style;
  using Mode = Description<"replace: the captions there are now go away. add: they stay.",
                           rfl::Literal<"replace", "add">>;
  DefaultVal<Mode> mode = Mode(rfl::Literal<"replace", "add">::make<"replace">());
};

void check_words(const std::vector<WordTime>& times, const CaptionParams& caption,
                 const std::string& path) {
  const std::size_t words = split_words(caption.text).size();
  if (words != times.size()) {
    throw OperationError(
        kOp, "words_mismatch",
        std::to_string(words) + " words in the text, " + std::to_string(times.size()) + " times",
        path + ".words");
  }
  Ms before = 0;
  for (std::size_t i = 0; i < times.size(); ++i) {
    const auto& [start, end] = times[i];
    if (start < before || end <= start || end > caption.duration_ms) {
      throw OperationError(kOp, "words_invalid",
                           "words must be in order, not overlap, last at least 1 ms and end "
                           "within duration_ms (" +
                               std::to_string(caption.duration_ms) + ")",
                           path + ".words." + std::to_string(i));
    }
    before = end;
  }
}

CreatedIds add_captions(ProjectDocument& document, const AddCaptionsParams& p,
                        const EditContext& context) {
  const std::vector<CaptionParams>& captions = raw(p.captions);
  const FullStylePatch& patch = p.style.value().value();
  patch.check(kOp);
  for (std::size_t i = 0; i < captions.size(); ++i) {
    const CaptionParams& caption = captions[i];
    const std::string path = "captions." + std::to_string(i);
    check_text(kOp, caption.text, path + ".text");
    check_not_negative(kOp, caption.start_ms.value(), path + ".start_ms");
    check_min_duration(document, kOp, caption.duration_ms, path + ".duration_ms");
    if (const auto& words = caption.words.value()) check_words(*words, caption, path);
  }

  CreatedIds created;
  auto track = std::ranges::find_if(document.tracks, is_caption_track);
  const bool replace = p.mode.value().value().name() == "replace";
  if (track != document.tracks.end()) {
    check_unlocked(kOp, *track);
    if (replace) items_of(*track)->clear();
  } else if (replace) {
    created.push_back(insert_track(
        document, kOp,
        {.kind = "overlay", .name = "Captions", .index = static_cast<Ms>(document.tracks.size())},
        context));
    track = std::prev(document.tracks.end());
    track->visit([](auto& t) {
      if constexpr (requires { t.captions; }) t.captions = std::optional(true);
    });
  } else {
    throw OperationError(kOp, "no_captions", "there is no caption track; use mode replace first",
                         "mode");
  }
  TextStyle style;
  patch.apply_to(style);
  for (const CaptionParams& caption : captions) {
    TextItem item;
    item.id = context.new_id();
    item.text = caption.text;
    item.timeline_start_ms = caption.start_ms.value();
    item.duration_ms = caption.duration_ms;
    item.style = style;
    item.words = caption.words.value();
    created.push_back(item.id);
    items_of(*track)->push_back(std::move(item));
  }
  return created;
}

}  // namespace

OperationSpec add_captions_spec() {
  return edit_spec<AddCaptionsParams>(
      kOp,
      "Put given captions on the caption track, which is made on top of all tracks if there is "
      "none. For the spoken words use make_captions, which works them out; this one is for "
      "captions that you write, such as a translation.",
      add_captions);
}

}  // namespace editor
