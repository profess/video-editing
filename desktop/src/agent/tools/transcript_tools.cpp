// What is said and what is silent on the timeline.
#include <algorithm>
#include <string>

#include "agent/tools/cut_ranges.hpp"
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
/// More silences or fillers are cut with cut_silences and cut_fillers, not one by one.
constexpr std::size_t kMaxListedRanges = 100;

Generic word_view(const Word& word) { return span(word.start_ms, word.end_ms, word.text); }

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
  OptionalStart start_ms;
  OptionalEnd end_ms;
  using MinMs = Description<"Shortest silence to return (ms).", Time>;
  DefaultVal<MinMs> min_ms = MinMs(Time(500));

  void check(const std::string& op) const { check_part(op, start_ms, end_ms); }
};

PerceptionResult get_silences(const ProjectDocument& document, const GetSilencesParams& p,
                              PerceptionContext& context) {
  const Track& track = inspect_track(document, "get_silences", p.track_id.value());
  const TimelineFootage footage = map_to_timeline(track, context.footage);
  const Ms shortest = raw(p.min_ms);
  const std::vector<Silence> silences = silences_in(footage, p.start_ms, p.end_ms, shortest);
  Array shown;
  for (std::size_t i = 0; i < std::min(silences.size(), kMaxListedRanges); ++i) {
    shown.push_back(span(silences[i].start_ms, silences[i].end_ms));
  }
  Object data;
  data["silences"] = Generic(shown);
  data["total"] = Generic(static_cast<std::int64_t>(silences.size()));
  if (silences.size() > kMaxListedRanges) {
    data["truncated_at_ms"] = Generic(silences[kMaxListedRanges].start_ms);
    data["note"] = Generic("use cut_silences to cut them all");
  }
  note_silences(footage, silences.empty(), shortest, data);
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
  const std::vector<Word> fillers = fillers_in(footage, {}, {});
  Array shown;
  for (std::size_t i = 0; i < std::min(fillers.size(), kMaxListedRanges); ++i) {
    shown.push_back(word_view(fillers[i]));
  }
  Object data;
  data["fillers"] = Generic(shown);
  data["total"] = Generic(static_cast<std::int64_t>(fillers.size()));
  if (fillers.size() > kMaxListedRanges) data["note"] = Generic("use cut_fillers to cut them all");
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
      "pauses of at least min_ms. To cut all silences, use cut_silences. To cut only some, pass "
      "their ranges unchanged to one remove_ranges call.",
      get_silences);
}

PerceptionTool find_fillers_spec() {
  return tool<FindFillersParams>(
      "find_fillers",
      "Return every filler word (um, uh, ah, er, hmm, in any spelling) on the current "
      "timeline, each with its exact timeline start and end (ms). To cut them all, use "
      "cut_fillers. To cut only some, pass their ranges to one remove_ranges call.",
      find_fillers);
}

}  // namespace editor
