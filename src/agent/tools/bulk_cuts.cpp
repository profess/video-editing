#include "agent/tools/bulk_cuts.hpp"

#include <algorithm>
#include <set>
#include <utility>

#include "agent/tools/cut_ranges.hpp"
#include "agent/tools/planned_edit_tool.hpp"
#include "footage/tokens.hpp"

namespace editor {
namespace {

using rfl::DefaultVal;
using rfl::Description;
using rfl::Generic;

/// What one `remove_ranges` accepts.
constexpr std::size_t kMaxRanges = 500;

using Range = std::pair<Ms, Ms>;

/// `ranges` must be sorted by their start.
PlannedEdit plan(const ProjectDocument& document, const std::vector<Range>& ranges,
                 const std::optional<std::string>& track_id) {
  const Ms one_frame = min_duration_ms(document);
  std::vector<Range> joined;  // as `remove_ranges` would, but also across its limit
  for (const auto& [start, end] : ranges) {
    if (!joined.empty() && start - joined.back().second < one_frame) {
      joined.back().second = std::max(joined.back().second, end);
    } else {
      joined.emplace_back(start, end);
    }
  }
  PlannedEdit cut{.count = static_cast<std::int64_t>(joined.size())};
  Ms removed_ms = 0;
  for (std::size_t end = joined.size(); end > 0;) {
    const std::size_t first = end > kMaxRanges ? end - kMaxRanges : 0;
    Generic::Array part;
    for (std::size_t i = first; i < end; ++i) {
      part.push_back(span(joined[i].first, joined[i].second));
      removed_ms += joined[i].second - joined[i].first;
    }
    Generic::Object params;
    params["ranges"] = Generic(part);
    if (track_id) params["track_id"] = Generic(*track_id);
    cut.requests.push_back({"remove_ranges", Generic(params)});
    end = first;
  }
  cut.removed_ms = removed_ms;
  return cut;
}

// --- cut_silences ---

struct CutSilencesParams {
  TrackId track_id;
  OptionalStart start_ms;
  OptionalEnd end_ms;
  using MinMs = Description<"Shortest silence to cut (ms).", Time>;
  DefaultVal<MinMs> min_ms = MinMs(Time(500));
  using KeepMs =
      Description<"How much of each silence stays (ms), half at each end.", IntBetween<0, 2000>>;
  DefaultVal<KeepMs> keep_ms = KeepMs(IntBetween<0, 2000>(0));

  void check(const std::string& op) const { check_part(op, start_ms, end_ms); }
};

PlannedEdit cut_silences(const ProjectDocument& document, const CutSilencesParams& p,
                         const FootageIndexes& indexes) {
  const Track& track = inspect_track(document, "cut_silences", p.track_id.value());
  const TimelineFootage footage = map_to_timeline(track, indexes);
  const Ms keep = raw(p.keep_ms);
  const Ms shortest = raw(p.min_ms);
  std::vector<Range> ranges;
  for (const Silence& silence : silences_in(footage, p.start_ms, p.end_ms, shortest)) {
    if (silence.end_ms - silence.start_ms <= keep) continue;
    ranges.emplace_back(silence.start_ms + keep / 2, silence.end_ms - (keep - keep / 2));
  }
  PlannedEdit cut = plan(document, ranges, p.track_id.value());
  note_silences(footage, ranges.empty(), std::max(shortest, keep), cut.notes);
  return cut;
}

// --- cut_fillers ---

struct CutFillersParams {
  TrackId track_id;
  OptionalStart start_ms;
  OptionalEnd end_ms;
  Description<"Filler words to leave in, for example [\"hmm\"].",
              std::optional<std::vector<std::string>>>
      except;

  void check(const std::string& op) const { check_part(op, start_ms, end_ms); }
};

PlannedEdit cut_fillers(const ProjectDocument& document, const CutFillersParams& p,
                        const FootageIndexes& indexes) {
  const Track& track = inspect_track(document, "cut_fillers", p.track_id.value());
  const TimelineFootage footage = map_to_timeline(track, indexes);
  std::set<std::u32string> kept;
  for (const std::string& word : p.except.value().value_or(std::vector<std::string>())) {
    kept.insert(filler_spelling(word));
  }
  std::vector<Range> ranges;
  for (const Word& word : fillers_in(footage, p.start_ms, p.end_ms)) {
    if (!kept.contains(filler_spelling(word.text))) {
      ranges.emplace_back(word.start_ms, word.end_ms);
    }
  }
  PlannedEdit cut = plan(document, ranges, p.track_id.value());
  note_transcript(footage, cut.notes);
  if (ranges.empty() && cut.notes.count("note") == 0) {
    cut.notes["note"] = Generic("no filler words found in the range");
  }
  return cut;
}

// --- split_at_shots ---

constexpr std::size_t kMaxSplits = 200;

struct SplitAtShotsParams {
  Description<"Id of the clip to split; on a video track.", std::string> clip_id;
  using MinMs = Description<"Shortest piece (ms).", Time>;
  DefaultVal<MinMs> min_ms = MinMs(Time(500));
};

/// The clip alone on a track, so that only its file counts.
VideoTrack only(const ProjectDocument& document, const std::string& clip_id) {
  for (const Track& track : document.tracks) {
    const std::vector<Clip>* clips = clips_of(track);
    if (!clips) continue;
    const auto clip = std::ranges::find(*clips, clip_id, &Clip::id);
    if (clip == clips->end()) continue;
    if (is_audio(track)) {
      throw OperationError("split_at_shots", "track_kind_mismatch",
                           "a clip on an audio track has no scene changes", "clip_id");
    }
    VideoTrack result;
    result.clips = std::vector<Clip>{*clip};
    return result;
  }
  throw OperationError("split_at_shots", "clip_not_found", "no clip with id " + clip_id, "clip_id");
}

PlannedEdit split_at_shots(const ProjectDocument& document, const SplitAtShotsParams& p,
                           const FootageIndexes& indexes) {
  const std::string& clip_id = p.clip_id.value();
  const Track track = only(document, clip_id);
  const Clip& clip = clips_of(track)->front();
  const TimelineFootage footage = map_to_timeline(track, indexes);
  const Ms shortest = std::max<Ms>(raw(p.min_ms), min_duration_ms(document));
  std::vector<Ms> splits;
  Ms last = clip.timeline_start_ms;
  for (const Shot& shot : footage.shots) {
    const Ms at = shot.start_ms;
    if (at - last < shortest || end_ms(clip) - at < shortest) continue;
    splits.push_back(at);
    last = at;
  }
  PlannedEdit cut;
  if (const auto files = footage.waiting_for("shots"); !files.empty()) {
    cut.notes["pending"] = Generic(to_array(files));
    cut.notes["note"] = Generic("scene detection is still running for this file");
  } else if (splits.empty()) {
    cut.notes["note"] =
        Generic("no scene change found in this clip that leaves pieces of at least " +
                std::to_string(shortest) + " ms (or scene detection failed)");
  }
  if (splits.size() > kMaxSplits) {
    cut.notes["note"] = Generic("only the first " + std::to_string(kMaxSplits) + " of " +
                                std::to_string(splits.size()) + " scene changes were split");
    splits.resize(kMaxSplits);
  }
  cut.removed_ms = 0;
  cut.count = static_cast<std::int64_t>(splits.size());
  for (std::size_t i = splits.size(); i > 0; --i) {
    cut.requests.push_back(request("split_clip", {{"clip_id", clip_id}, {"at_ms", splits[i - 1]}}));
  }
  return cut;
}

}  // namespace

std::vector<PlannedEditTool> bulk_cut_tools() {
  return {
      planned_tool<CutSilencesParams>(
          "cut_silences",
          "Cut all silences from the timeline and close the gaps, in one step. Use this instead of "
          "get_silences and remove_ranges unless you must choose silences one by one. Without "
          "track_id it cuts the silences of the main track from the whole timeline.",
          cut_silences),
      planned_tool<CutFillersParams>(
          "cut_fillers",
          "Cut all filler words (um, uh, ah, er, hmm, in any spelling) from the timeline and close "
          "the gaps, in one step. Without track_id it cuts the fillers of the main track from the "
          "whole timeline.",
          cut_fillers),
      planned_tool<SplitAtShotsParams>(
          "split_at_shots",
          "Split a clip at every scene change of its footage, in one step. Nothing is removed; "
          "`ranges` in the answer is the number of splits. The first piece keeps the clip's id.",
          split_at_shots),
  };
}

}  // namespace editor
