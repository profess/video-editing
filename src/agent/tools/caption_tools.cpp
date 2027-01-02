#include "agent/tools/caption_tools.hpp"

#include <algorithm>
#include <cmath>

#include "agent/tools/cut_ranges.hpp"
#include "agent/tools/planned_edit_tool.hpp"
#include "document/properties.hpp"
#include "document/text.hpp"
#include "document/time_map.hpp"
#include "footage/layer_state.hpp"

namespace editor {
namespace {

using rfl::Description;
using rfl::Generic;

constexpr const char* kTool = "make_captions";
constexpr std::size_t kMaxCaptions = 5000;
/// What one `add_captions` accepts.
constexpr std::size_t kMaxInRequest = 500;
constexpr std::size_t kMaxLetters = 84;
/// A longer pause between two words begins a new caption.
constexpr Ms kPauseMs = 600;
/// A caption stays until the next one if that comes this soon, or else for `kStayMs`.
constexpr Ms kNearMs = 200;
constexpr Ms kStayMs = 300;

struct SpokenWord {
  Ms start_ms = 0;
  Ms end_ms = 0;
  std::string text;
  /// Its language puts spaces between words.
  bool spaced = true;
};

struct Caption {
  std::vector<SpokenWord> words;
  Ms end_ms = 0;

  Ms start_ms() const { return words.front().start_ms; }
  std::string text() const {
    std::string text;
    for (std::size_t i = 0; i < words.size(); ++i) {
      if (i > 0 && (words[i].spaced || words[i - 1].spaced)) text += " ";
      text += words[i].text;
    }
    return text;
  }
  bool is_spaced() const { return std::ranges::all_of(words, &SpokenWord::spaced); }
};

/// The words of a track, one after the other, each at least 1 ms long.
std::vector<SpokenWord> spoken_words(const TimelineFootage& footage) {
  std::vector<SpokenWord> words;
  Ms before = 0;
  for (const TimelineSentence& sentence : footage.sentences) {
    for (const Word& word : sentence.words) {
      std::string text;
      for (const std::string& part : split_words(word.text)) text += part;
      if (text.empty()) continue;
      const Ms start = std::max(word.start_ms, before);
      before = std::max(word.end_ms, start + 1);
      words.push_back({start, before, std::move(text), sentence.spaced});
    }
  }
  return words;
}

bool ends_sentence(const std::string& word) {
  constexpr std::u32string_view marks = U".!?…。！？";
  return marks.find(decode_utf8(word).back()) != marks.npos;
}

bool begins_caption(const Caption& current, const SpokenWord& word, std::size_t max_words) {
  const SpokenWord& last = current.words.back();
  return current.words.size() >= max_words || word.start_ms - last.end_ms > kPauseMs ||
         ends_sentence(last.text) || last.spaced != word.spaced ||
         character_count(current.text()) + character_count(word.text) + (word.spaced ? 1 : 0) >
             kMaxLetters;
}

void set_ends(std::vector<Caption>& captions, Ms track_end) {
  for (std::size_t i = 0; i < captions.size(); ++i) {
    const Ms said = captions[i].words.back().end_ms;
    Ms end = std::min(said + kStayMs, std::max(track_end, said));
    if (i + 1 < captions.size()) {
      const Ms next = captions[i + 1].start_ms();
      end = next - said < kNearMs ? next : std::min(end, next);
    }
    captions[i].end_ms = end;
  }
}

/// A caption that is shorter than a frame goes to the next one, or to the one before.
void join_short(std::vector<Caption>& captions, Ms one_frame) {
  for (std::size_t i = 0; i < captions.size() && captions.size() > 1;) {
    if (captions[i].end_ms - captions[i].start_ms() >= one_frame) {
      ++i;
      continue;
    }
    const std::size_t first = i + 1 < captions.size() ? i : i - 1;
    std::vector<SpokenWord>& later = captions[first + 1].words;
    captions[first].words.insert(captions[first].words.end(), later.begin(), later.end());
    captions[first].end_ms = captions[first + 1].end_ms;
    captions.erase(captions.begin() + static_cast<std::ptrdiff_t>(first) + 1);
    i = first;
  }
}

std::vector<Caption> group(const std::vector<SpokenWord>& words, std::size_t max_words,
                           Ms track_end, Ms one_frame) {
  std::vector<Caption> captions;
  for (const SpokenWord& word : words) {
    if (captions.empty() || begins_caption(captions.back(), word, max_words)) {
      captions.emplace_back();
    }
    captions.back().words.push_back(word);
  }
  set_ends(captions, track_end);
  join_short(captions, one_frame);
  // Alone and too short: it stays a little longer than what was said.
  if (captions.size() == 1) {
    captions[0].end_ms = std::max(captions[0].end_ms, captions[0].start_ms() + one_frame);
  }
  return captions;
}

Generic style_of(const std::string& look, const std::string& position,
                 const ProjectSettings& settings) {
  const int side = std::min(raw(settings.width), raw(settings.height));
  const auto size = [&](double part) {
    return std::clamp(static_cast<int>(std::lround(part * side)), 8, 400);
  };
  Generic::Object style = object({{"font_size", size(0.05)},
                                  {"color", "#FFFFFF"},
                                  {"position", position},
                                  {"font", "helvetica_neue"},
                                  {"bold", true},
                                  {"align", "center"},
                                  {"width_percent", 80}})
                              .to_object()
                              .value();
  if (look == "plain") {
    style["outline_percent"] = Generic(8);
  } else if (look == "box") {
    style["background"] = Generic(true);
    style["box_opacity_percent"] = Generic(70);
    style["box_corner_percent"] = Generic(20);
  } else {
    style["font"] = Generic("avenir_next");
    style["uppercase"] = Generic(true);
    style["font_size"] = Generic(size(0.09));
    style["outline_percent"] = Generic(12);
    style["highlight_color"] = Generic("#FFD60A");
    style["enter"] = Generic("pop");
    // Away from the edge, where phones show buttons.
    style["y_percent"] = Generic(position == "bottom" ? -15 : position == "top" ? 15 : 0);
  }
  return Generic(style);
}

Generic to_params(const Caption& caption) {
  Generic::Object params = object({{"text", caption.text()},
                                   {"start_ms", caption.start_ms()},
                                   {"duration_ms", caption.end_ms - caption.start_ms()}})
                               .to_object()
                               .value();
  if (caption.is_spaced()) {
    Generic::Array words;
    for (const SpokenWord& word : caption.words) {
      words.push_back(span(word.start_ms - caption.start_ms(), word.end_ms - caption.start_ms()));
    }
    params["words"] = Generic(words);
  }
  return Generic(params);
}

struct MakeCaptionsParams {
  Description<"Track whose speech is shown. Default: Main.", std::optional<std::string>> track_id;
  Description<"Words at a time. Leave it out unless the user says.",
              std::optional<IntBetween<1, 12>>>
      max_words;
  Description<
      "plain: white with an outline. box: on a dark box. highlight: large capitals, the word being "
      "said in yellow. Leave it out unless the user asks for a look.",
      std::optional<rfl::Literal<"plain", "box", "highlight">>>
      look;
  Description<"Default bottom.", std::optional<TextPosition>> position;
};

}  // namespace

UsualCaptions usual_captions(const ProjectSettings& settings) {
  if (raw(settings.height) > raw(settings.width)) return {.look = "highlight", .max_words = 3};
  return {.look = "plain", .max_words = 4};
}

Speech speech_on(
    const Track& track,
    const std::function<const FootageLayers&(const std::string& asset_id)>& layers_of) {
  const std::vector<Clip>* clips = clips_of(track);
  if (!clips) return Speech::none;
  bool any = false;
  for (const Clip& clip : *clips) {
    if (is_disabled(clip) || !words_are_heard(clip)) continue;  // as `map_to_timeline`
    const Layer<TranscriptData>& layer = layers_of(clip.asset_id).transcript;
    const LayerState state = layer_state(layer);
    if (state == LayerState::not_yet || state == LayerState::partly) return Speech::waiting;
    const TranscriptData* heard = layer.available();
    any = any || (heard && std::ranges::any_of(heard->sentences, [&](const Sentence& said) {
                    return said.start_ms < clip.source_out_ms && said.end_ms > clip.source_in_ms;
                  }));
  }
  return any ? Speech::ready : Speech::none;
}

PlannedEdit plan_captions(const ProjectDocument& document, const FootageIndexes& indexes,
                          const CaptionOptions& options) {
  const Track& track = inspect_track(
      document, kTool,
      options.track_id.empty() ? std::nullopt : std::optional<std::string>(options.track_id));
  const TimelineFootage footage = map_to_timeline(track, indexes);
  PlannedEdit edit;
  note_transcript(footage, edit.notes);
  const std::vector<SpokenWord> words = spoken_words(footage);
  if (words.empty()) return edit;

  const UsualCaptions usual = usual_captions(document.settings);
  const std::vector<Caption> captions =
      group(words, static_cast<std::size_t>(options.max_words.value_or(usual.max_words)),
            end_ms(clips_of(track)->back()), min_duration_ms(document));
  if (captions.size() > kMaxCaptions) {
    throw OperationError(kTool, "too_many_captions",
                         "that would be " + std::to_string(captions.size()) +
                             " captions; at most " + std::to_string(kMaxCaptions) +
                             " are possible: use more words per caption",
                         "max_words");
  }
  std::string look = options.look.value_or(usual.look);
  if (look == "highlight" && !captions.front().is_spaced()) {
    look = "plain";
    if (options.look) {
      edit.notes["look_note"] =
          Generic("this language has no spaces between words, so the look is plain");
    }
  }
  const Generic style =
      style_of(look, options.position.empty() ? "bottom" : options.position, document.settings);
  for (std::size_t first = 0; first < captions.size(); first += kMaxInRequest) {
    Generic::Array part;
    for (std::size_t i = first; i < std::min(first + kMaxInRequest, captions.size()); ++i) {
      part.push_back(to_params(captions[i]));
    }
    edit.requests.push_back(
        request("add_captions",
                {{"captions", part}, {"style", style}, {"mode", first == 0 ? "replace" : "add"}}));
  }
  edit.count = static_cast<std::int64_t>(captions.size());
  edit.details["start_ms"] = Generic(captions.front().start_ms());
  edit.details["end_ms"] = Generic(captions.back().end_ms);
  Generic::Array texts;
  for (std::size_t i = 0; i < std::min<std::size_t>(captions.size(), 3); ++i) {
    texts.emplace_back(captions[i].text());
  }
  edit.details["first_texts"] = Generic(texts);
  return edit;
}

PlannedEditTool make_captions_tool() {
  return planned_tool<MakeCaptionsParams>(
      kTool,
      "Show the spoken words on the picture as captions, in one step. Replaces the captions there "
      "are, also corrected ones. Captions don't follow later cuts: call it last, and again after "
      "cuts.",
      [](const ProjectDocument& document, const MakeCaptionsParams& p,
         const FootageIndexes& indexes) {
        CaptionOptions options{.track_id = p.track_id.value().value_or("")};
        if (const auto& words = p.max_words.value()) options.max_words = words->value();
        if (const auto& look = p.look.value()) options.look = look->name();
        if (const auto& position = p.position.value()) options.position = position->name();
        return plan_captions(document, indexes, options);
      });
}

}  // namespace editor
