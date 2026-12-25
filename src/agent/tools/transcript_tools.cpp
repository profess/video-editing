// What is said and what is silent on the timeline.
#include <algorithm>
#include <string>

#include "agent/tools/perception_common.hpp"
#include "agent/tools/perception_specs.hpp"
#include "footage/tokens.hpp"

namespace editor {
namespace {

using rfl::DefaultVal;
using rfl::Description;
using rfl::Generic;
using Object = rfl::Generic::Object;
using Array = rfl::Generic::Array;

constexpr Ms kMaxTranscriptSpan = 600'000;
constexpr std::size_t kMaxWords = 2'000;
constexpr std::size_t kMaxMatches = 20;
/// Results meant to be cut are capped at what one remove_ranges call accepts.
constexpr std::size_t kMaxCutRanges = 500;

Generic word_view(const Word& word) { return span(word.start_ms, word.end_ms, word.text); }

/// Adds why a transcript result may be empty.
void note_transcript(const TimelineFootage& footage, Object& data) {
  if (const auto files = footage.waiting_for("transcript"); !files.empty()) {
    data["pending"] = Generic(to_array(files));
    data["note"] = Generic("transcription is still running for these files");
  } else if (footage.sentences.empty()) {
    data["note"] = Generic("no speech found (no audio, nothing said, or transcription failed)");
  }
}

// --- get_transcript ---

struct GetTranscriptParams {
  TrackId track_id;
  Start start_ms;
  End end_ms;

  void check(const std::string& op) const {
    if (raw(end_ms) <= raw(start_ms)) {
      throw OperationError(op, "params_invalid", "end_ms must be greater than start_ms");
    }
    if (raw(end_ms) - raw(start_ms) > kMaxTranscriptSpan) {
      throw OperationError(
          op, "params_invalid",
          "the range may span at most " + std::to_string(kMaxTranscriptSpan) + " ms");
    }
  }
};

PerceptionResult get_transcript(const ProjectDocument& document, const GetTranscriptParams& p,
                                PerceptionContext& context) {
  const Track& track = inspect_track(document, "get_transcript", p.track_id.value());
  const TimelineFootage footage = map_to_timeline(track, context.footage);
  std::vector<Word> words = footage.words();
  std::erase_if(words, [&](const Word& word) {
    const Ms middle = (word.start_ms + word.end_ms) / 2;
    return middle < raw(p.start_ms) || middle >= raw(p.end_ms);
  });
  Array shown;
  for (std::size_t i = 0; i < std::min(words.size(), kMaxWords); ++i) {
    shown.push_back(word_view(words[i]));
  }
  Object data;
  data["words"] = Generic(shown);
  if (words.size() > kMaxWords) data["truncated_at_ms"] = Generic(words[kMaxWords].start_ms);
  note_transcript(footage, data);
  return {Generic(data), {}};
}

// --- find_in_transcript ---

struct FindInTranscriptParams {
  TrackId track_id;
  Description<"Word or phrase to find.", rfl::Validator<std::string, Characters<1, 200>>> query =
      rfl::Validator<std::string, Characters<1, 200>>("x");
};

PerceptionResult find_in_transcript(const ProjectDocument& document,
                                    const FindInTranscriptParams& p, PerceptionContext& context) {
  const Track& track = inspect_track(document, "find_in_transcript", p.track_id.value());
  const TimelineFootage footage = map_to_timeline(track, context.footage);
  const std::vector<Word> words = footage.words();
  std::vector<std::u32string> tokens;
  std::vector<std::size_t> word_of;  // the word each token came from
  for (std::size_t i = 0; i < words.size(); ++i) {
    for (std::u32string& token : normalize_tokens(words[i].text)) {
      tokens.push_back(std::move(token));
      word_of.push_back(i);
    }
  }

  const std::vector<std::u32string> query = normalize_tokens(raw(p.query));
  Array matches;
  std::int64_t total = 0;
  for (std::size_t i = 0; !query.empty() && i + query.size() <= tokens.size(); ++i) {
    const auto start = tokens.begin() + static_cast<std::ptrdiff_t>(i);
    if (!std::equal(query.begin(), query.end(), start)) continue;
    ++total;
    if (matches.size() == kMaxMatches) continue;
    const std::size_t first = word_of[i];
    const std::size_t last = word_of[i + query.size() - 1];
    std::string text;
    for (std::size_t w = first; w <= last; ++w) text += words[w].text;
    matches.push_back(span(words[first].start_ms, words[last].end_ms, text));
  }
  Object data;
  data["matches"] = Generic(matches);
  data["total"] = Generic(total);
  note_transcript(footage, data);
  return {Generic(data), {}};
}

// --- get_silences ---

struct GetSilencesParams {
  TrackId track_id;
  Description<"Timeline start (ms). Default: start of the timeline.", std::optional<Time>> start_ms;
  Description<"Timeline end (ms). Default: end of the timeline.", std::optional<Time>> end_ms;
  using MinMs = Description<"Shortest silence to return (ms).", Time>;
  DefaultVal<MinMs> min_ms = MinMs(Time(500));

  void check(const std::string& op) const {
    const auto& start = start_ms.value();
    const auto& end = end_ms.value();
    if (start && end && end->value() <= start->value()) {
      throw OperationError(op, "params_invalid", "end_ms must be greater than start_ms");
    }
  }
};

PerceptionResult get_silences(const ProjectDocument& document, const GetSilencesParams& p,
                              PerceptionContext& context) {
  const Track& track = inspect_track(document, "get_silences", p.track_id.value());
  const TimelineFootage footage = map_to_timeline(track, context.footage);
  const Ms shortest = raw(p.min_ms);
  std::vector<Silence> silences;
  for (Silence silence : footage.silences) {
    if (const auto& start = p.start_ms.value()) {
      silence.start_ms = std::max(silence.start_ms, start->value());
    }
    if (const auto& end = p.end_ms.value()) silence.end_ms = std::min(silence.end_ms, end->value());
    const Ms length = silence.end_ms - silence.start_ms;
    if (length > 0 && length >= shortest) silences.push_back(silence);
  }

  Array shown;
  for (std::size_t i = 0; i < std::min(silences.size(), kMaxCutRanges); ++i) {
    shown.push_back(span(silences[i].start_ms, silences[i].end_ms));
  }
  Object data;
  data["silences"] = Generic(shown);
  if (silences.size() > kMaxCutRanges) {
    data["truncated_at_ms"] = Generic(silences[kMaxCutRanges].start_ms);
  }
  if (const auto files = footage.waiting_for("silences"); !files.empty()) {
    data["pending"] = Generic(to_array(files));
    data["note"] = Generic("silence detection is still running for these files");
  } else if (silences.empty()) {
    data["note"] = Generic("no silence of at least " + std::to_string(shortest) +
                           " ms found in the range (or no audio, or silence detection failed)");
  }
  return {Generic(data), {}};
}

// --- find_fillers ---

struct FindFillersParams {
  TrackId track_id;
};

PerceptionResult find_fillers(const ProjectDocument& document, const FindFillersParams& p,
                              PerceptionContext& context) {
  const Track& track = inspect_track(document, "find_fillers", p.track_id.value());
  const TimelineFootage footage = map_to_timeline(track, context.footage);
  Array fillers;
  std::int64_t total = 0;
  for (const Word& word : footage.words()) {
    if (!is_filler(word.text)) continue;
    ++total;
    if (fillers.size() < kMaxCutRanges) fillers.push_back(word_view(word));
  }
  Object data;
  data["fillers"] = Generic(fillers);
  data["total"] = Generic(total);
  note_transcript(footage, data);
  return {Generic(data), {}};
}

}  // namespace

PerceptionTool get_transcript_spec() {
  return tool<GetTranscriptParams>(
      "get_transcript",
      "Return the spoken words between two timeline times, each with its exact timeline start "
      "and end (ms). Use it for word-level detail the footage log leaves out.",
      get_transcript);
}

PerceptionTool find_in_transcript_spec() {
  return tool<FindInTranscriptParams>(
      "find_in_transcript",
      "Find where a word or phrase is said. Returns every match (up to 20) with its timeline "
      "start and end (ms). Matching ignores case and punctuation.",
      find_in_transcript);
}

PerceptionTool get_silences_spec() {
  return tool<GetSilencesParams>(
      "get_silences",
      "Return the silent ranges (no sound) on the current timeline, each with its exact "
      "timeline start and end (ms). Optionally only between start_ms and end_ms, and only "
      "pauses of at least min_ms. To cut silences, pass these ranges unchanged to one "
      "remove_ranges call.",
      get_silences);
}

PerceptionTool find_fillers_spec() {
  return tool<FindFillersParams>(
      "find_fillers",
      "Return every filler word (um, uh, ah, er, hmm, in any spelling) on the current "
      "timeline, each with its exact timeline start and end (ms). Cut them with one "
      "remove_ranges call.",
      find_fillers);
}

}  // namespace editor
