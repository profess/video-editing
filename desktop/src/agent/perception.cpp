#include "agent/perception.hpp"

#include <xlocale.h>

#include <algorithm>
#include <cmath>
#include <cwctype>
#include <optional>
#include <set>

#include "document/text.hpp"
#include "document/timeline.hpp"
#include "operations/make_spec.hpp"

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
constexpr Ms kEndRetry = 250;
/// Results meant to be cut are capped at what one remove_ranges call accepts.
constexpr std::size_t kMaxCutRanges = 500;

using Time = rfl::Validator<Ms, rfl::Minimum<0>>;
using TrackId =
    Description<"Track to inspect. Defaults to the main video track.", std::optional<std::string>>;
using Start = Description<"Timeline start (ms).", Time>;
using End = Description<"Timeline end (ms).", Time>;

// --- the timeline's footage ---

/// The given media track, or the main track without an id. Frames need a video track.
const Track& inspect_track(const ProjectDocument& document, const std::string& op,
                           const std::optional<std::string>& id) {
  const Track* track = id ? find_track(document, *id) : &main_track(document);
  if (!track)
    throw OperationError(op, "track_not_found", "no track with id " + id.value_or(""), "track_id");
  if (is_overlay(*track) || (op == "view_frames" && !is_video(*track))) {
    throw OperationError(op, "track_kind_mismatch", "select a compatible media track", "track_id");
  }
  return *track;
}

Array to_array(const std::vector<std::string>& names) { return {names.begin(), names.end()}; }

Generic span(Ms start, Ms end) {
  Object item;
  item["start_ms"] = Generic(start);
  item["end_ms"] = Generic(end);
  return Generic(item);
}

Generic span(Ms start, Ms end, const std::string& text) {
  Object item = span(start, end).to_object().value();
  item["text"] = Generic(strip(text));
  return Generic(item);
}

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

/// Exactly one filler token, in any spelling ("Umm,", "Hmm.", "ah").
bool is_filler(const std::string& text) {
  // Spellings with repeated letters collapsed: um/umm -> um, hmm -> hm, mm/mmm -> m.
  static const std::set<std::u32string> fillers = {U"um",  U"uh", U"uhm", U"ah", U"er",
                                                   U"erm", U"hm", U"m",   U"mhm"};
  std::vector<std::u32string> tokens = normalize_tokens(text);
  if (tokens.size() != 1) return false;
  std::u32string& token = tokens.front();
  const auto repeated = std::ranges::unique(token);
  token.erase(repeated.begin(), repeated.end());
  return fillers.contains(token);
}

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

// --- view_frames ---

struct ViewFramesParams {
  TrackId track_id;
  Start start_ms;
  End end_ms;
  using Count = Description<"Number of frames (1-8).", IntBetween<1, 8>>;
  DefaultVal<Count> count = Count(IntBetween<1, 8>(6));

  void check(const std::string& op) const {
    if (raw(end_ms) < raw(start_ms)) {
      throw OperationError(op, "params_invalid", "end_ms must not be before start_ms");
    }
  }
};

/// `count` times spread evenly from start to end, both included.
std::vector<Ms> sample_times(Ms start, Ms end, int count) {
  if (count == 1 || end == start) return {start};
  std::vector<Ms> times;
  times.reserve(static_cast<std::size_t>(count));
  for (int i = 0; i < count; ++i) {
    // nearbyint rounds halves to even, as Python's round does.
    times.push_back(start + static_cast<Ms>(std::nearbyint(static_cast<double>(i * (end - start)) /
                                                           (count - 1))));
  }
  return times;
}

/// The clip on screen at `at`; the project's last instant counts as its last frame.
const Clip* clip_at(const Track& track, Ms at, Ms project_end) {
  const Ms probe = at == project_end && at > 0 ? at - 1 : at;
  for (const Clip& clip : *clips_of(track)) {
    if (clip.timeline_start_ms <= probe && probe < end_ms(clip)) return &clip;
  }
  return nullptr;
}

/// The very end of a file often has no decodable frame, so it is retried a little earlier.
std::optional<std::string> grab(FrameSource& frames, const Clip& clip, Ms source_ms) {
  for (const Ms at : {source_ms, std::max(clip.source_in_ms, source_ms - kEndRetry)}) {
    try {
      return frames.frame(clip.asset_id, at);
    } catch (const FrameUnavailable&) {
      continue;
    }
  }
  return std::nullopt;
}

PerceptionResult view_frames(const ProjectDocument& document, const ViewFramesParams& p,
                             PerceptionContext& context) {
  const std::string op = "view_frames";
  if (!context.frames) {
    throw OperationError(op, "frames_unavailable", "frames are not available here");
  }
  if (context.view_calls_left <= 0) {
    throw OperationError(op, "view_limit",
                         "no view_frames calls left in this request; decide from what you have");
  }
  const Ms start = raw(p.start_ms);
  const Ms end = raw(p.end_ms);
  const Ms project_end = duration_ms(document);
  if (end > project_end) {
    throw OperationError(
        op, "outside_timeline",
        "end_ms is after the end of the project (" + std::to_string(project_end) + " ms)",
        "end_ms");
  }
  const Track& track = inspect_track(document, op, p.track_id.value());
  --context.view_calls_left;

  const int count = raw(p.count);
  PerceptionResult result;
  Array frames;
  for (const Ms at : sample_times(start, end, count)) {
    const Clip* clip = clip_at(track, at, project_end);
    std::optional<std::string> jpeg;
    if (clip) {
      const Ms source = clip->source_in_ms + (at - clip->timeline_start_ms);
      jpeg = grab(*context.frames, *clip, std::min(source, clip->source_out_ms - 1));
    }
    Object frame;
    frame["at_ms"] = Generic(at);
    frame["kind"] = Generic(!clip ? "gap" : jpeg ? "clip" : "unavailable");
    frames.push_back(Generic(frame));
    if (jpeg) {
      result.images.push_back({"Frame at " + std::to_string(at) + " ms", std::move(*jpeg)});
    }
  }
  Object data;
  data["frames"] = Generic(frames);
  data["spacing_ms"] = Generic(count > 1 ? (end - start) / (count - 1) : Ms{0});
  data["calls_left"] = Generic(static_cast<std::int64_t>(context.view_calls_left));
  data["note"] =
      Generic(result.images.empty() ? "no images: every sampled time is a gap or unavailable"
                                    : "the images follow in the next message");
  result.data = Generic(data);
  return result;
}

template <class Params, class Run>
PerceptionTool tool(std::string name, std::string description, Run run, bool needs_vision = false) {
  Generic schema = flat_schema(rfl::json::to_schema<Params>());
  auto checked = [name, schema, run](const ProjectDocument& document, const Generic& arguments,
                                     PerceptionContext& context) {
    return run(document, read_params<Params>(name, schema, arguments), context);
  };
  return {std::move(name), std::move(description), std::move(schema), needs_vision,
          std::move(checked)};
}

}  // namespace

std::vector<std::u32string> normalize_tokens(const std::string& text) {
  static const locale_t locale = newlocale(LC_CTYPE_MASK, "en_US.UTF-8", nullptr);
  std::vector<std::u32string> tokens(1);
  for (const char32_t c : decode_utf8(text)) {
    const auto lower = static_cast<char32_t>(towlower_l(static_cast<wint_t>(c), locale));
    if (iswalnum_l(static_cast<wint_t>(lower), locale) || lower == U'_' || lower == U'\'') {
      tokens.back() += lower;
    } else if (!tokens.back().empty()) {
      tokens.emplace_back();
    }
  }
  for (std::u32string& token : tokens) {
    const std::size_t first = token.find_first_not_of(U'\'');
    token = first == std::u32string::npos
                ? std::u32string()
                : token.substr(first, token.find_last_not_of(U'\'') - first + 1);
  }
  std::erase_if(tokens, [](const std::u32string& token) { return token.empty(); });
  return tokens;
}

const std::vector<PerceptionTool>& perception_tools() {
  static const std::vector<PerceptionTool> tools = {
      tool<GetTranscriptParams>(
          "get_transcript",
          "Return the spoken words between two timeline times, each with its exact timeline start "
          "and end (ms). Use it for word-level detail the footage log leaves out.",
          get_transcript),
      tool<FindInTranscriptParams>(
          "find_in_transcript",
          "Find where a word or phrase is said. Returns every match (up to 20) with its timeline "
          "start and end (ms). Matching ignores case and punctuation.",
          find_in_transcript),
      tool<GetSilencesParams>(
          "get_silences",
          "Return the silent ranges (no sound) on the current timeline, each with its exact "
          "timeline start and end (ms). Optionally only between start_ms and end_ms, and only "
          "pauses of at least min_ms. To cut silences, pass these ranges unchanged to one "
          "remove_ranges call.",
          get_silences),
      tool<FindFillersParams>(
          "find_fillers",
          "Return every filler word (um, uh, ah, er, hmm, in any spelling) on the current "
          "timeline, each with its exact timeline start and end (ms). Cut them with one "
          "remove_ranges call.",
          find_fillers),
      tool<ViewFramesParams>(
          "view_frames",
          "Look at the video: returns `count` frames evenly spaced from start_ms to end_ms (both "
          "included), as images labeled with their timeline time. Use it to check what is on "
          "screen and to find the exact moment of a visual event: look at a wide range first, "
          "then narrow it down. Frames show the source video without the project's text overlays.",
          view_frames, true),
  };
  return tools;
}

}  // namespace editor
