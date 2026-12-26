#include "agent/tools/bulk_cuts.hpp"

#include <algorithm>
#include <set>
#include <utility>

#include "agent/tools/cut_ranges.hpp"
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
BulkCut plan(const ProjectDocument& document, const std::vector<Range>& ranges,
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
  BulkCut cut{.ranges = static_cast<std::int64_t>(joined.size())};
  for (std::size_t end = joined.size(); end > 0;) {
    const std::size_t first = end > kMaxRanges ? end - kMaxRanges : 0;
    Generic::Array part;
    for (std::size_t i = first; i < end; ++i) {
      part.push_back(span(joined[i].first, joined[i].second));
      cut.removed_ms += joined[i].second - joined[i].first;
    }
    Generic::Object params;
    params["ranges"] = Generic(part);
    if (track_id) params["track_id"] = Generic(*track_id);
    cut.requests.push_back({"remove_ranges", Generic(params)});
    end = first;
  }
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

BulkCut cut_silences(const ProjectDocument& document, const CutSilencesParams& p,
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
  BulkCut cut = plan(document, ranges, p.track_id.value());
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

BulkCut cut_fillers(const ProjectDocument& document, const CutFillersParams& p,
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
  BulkCut cut = plan(document, ranges, p.track_id.value());
  note_transcript(footage, cut.notes);
  if (ranges.empty() && cut.notes.count("note") == 0) {
    cut.notes["note"] = Generic("no filler words found in the range");
  }
  return cut;
}

template <class Params, class Plan>
BulkCutTool bulk_tool(std::string name, std::string description, Plan plan_cut) {
  Generic schema = flat_schema(rfl::json::to_schema<Params>());
  auto checked = [name, schema, plan_cut](const ProjectDocument& document, const Generic& arguments,
                                          const FootageIndexes& indexes) {
    return plan_cut(document, read_params<Params>(name, schema, arguments), indexes);
  };
  return {std::move(name), std::move(description), std::move(schema), std::move(checked)};
}

}  // namespace

const std::vector<BulkCutTool>& bulk_cut_tools() {
  static const std::vector<BulkCutTool> tools = {
      bulk_tool<CutSilencesParams>(
          "cut_silences",
          "Cut all silences from the timeline and close the gaps, in one step. Use this instead of "
          "get_silences and remove_ranges unless you must choose silences one by one. Without "
          "track_id it cuts the silences of the main track from the whole timeline.",
          cut_silences),
      bulk_tool<CutFillersParams>(
          "cut_fillers",
          "Cut all filler words (um, uh, ah, er, hmm, in any spelling) from the timeline and close "
          "the gaps, in one step. Without track_id it cuts the fillers of the main track from the "
          "whole timeline.",
          cut_fillers),
  };
  return tools;
}

}  // namespace editor
