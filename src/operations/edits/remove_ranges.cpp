// Cuts many timeline ranges in one validated step, so "cut the silences" is one tool call.
#include <algorithm>
#include <utility>

#include "operations/specs.hpp"
#include "operations/support/common.hpp"
#include "operations/support/make_spec.hpp"

namespace editor {
namespace {

using rfl::DefaultVal;
using rfl::Description;

struct TimeRange {
  Description<"Timeline start (ms), inclusive.", rfl::Validator<Ms, rfl::Minimum<0>>> start_ms;
  Description<"Timeline end (ms), exclusive; greater than start_ms.", Ms> end_ms;
};

struct RemoveRangesParams {
  using Ranges = rfl::Validator<std::vector<TimeRange>,
                                rfl::Size<rfl::AllOf<rfl::Minimum<1>, rfl::Maximum<500>>>>;
  Description<"Timeline ranges to remove.", Ranges> ranges = Ranges(std::vector<TimeRange>(1));
  using Ripple = Description<"Close the gaps left by the removed ranges.", bool>;
  DefaultVal<Ripple> ripple = Ripple(true);
  Description<
      "Cut only this video track. Omit to cut the main track and every sync-locked video track.",
      std::optional<std::string>>
      track_id;

  static void check_item(const std::string& op, const std::string& path, const rfl::Generic& item) {
    const auto range = rfl::from_generic<TimeRange>(item).value();
    if (range.end_ms.value() <= raw(range.start_ms)) {
      throw OperationError(op, "params_invalid", "end_ms must be greater than start_ms", path);
    }
  }
};

using Range = std::pair<Ms, Ms>;

/// Sorts ranges and merges those that overlap, touch, or are less than `min_gap` apart. With one
/// frame as the gap, no piece shorter than a frame is left between two ranges.
std::vector<Range> merge_ranges(std::vector<Range> ranges, Ms min_gap) {
  std::sort(ranges.begin(), ranges.end());
  std::vector<Range> merged;
  for (const auto& [start, end] : ranges) {
    if (!merged.empty() &&
        (start <= merged.back().second || start - merged.back().second < min_gap)) {
      merged.back().second = std::max(merged.back().second, end);
    } else {
      merged.emplace_back(start, end);
    }
  }
  return merged;
}

/// Widens a range edge that falls less than one frame inside a clip to that clip's edge,
/// repeating until no edge moves, so no piece shorter than a frame is left behind.
Range snap_to_clips(const ProjectDocument& document, const std::vector<Track*>& tracks,
                    Range range) {
  const Ms min_ms = min_duration_ms(document);
  auto& [start, end] = range;
  Range before;
  do {
    before = range;
    for (const Track* track : tracks) {
      for (const Clip& clip : *clips_of(*track)) {
        const Ms clip_start = clip.timeline_start_ms;
        const Ms clip_end = end_ms(clip);
        if (clip_start < start && start < clip_end && start - clip_start < min_ms) {
          start = clip_start;
        }
        if (clip_start < end && end < clip_end && clip_end - end < min_ms) end = clip_end;
      }
    }
  } while (range != before);
  return range;
}

/// Removes [start, end) from one track without moving anything. Only a clip split in two needs a
/// new id, for its right piece; it is added to `created`.
void cut(Track& track, Ms start, Ms end, const EditContext& context, CreatedIds& created) {
  std::vector<Clip> kept;
  for (const Clip& clip : *clips_of(track)) {
    const Ms clip_start = clip.timeline_start_ms;
    const Ms clip_end = end_ms(clip);
    if (clip_end <= start || clip_start >= end) {
      kept.push_back(clip);
      continue;
    }
    if (clip_start < start) {
      Clip left = clip;
      left.source_out_ms = clip.source_in_ms + (start - clip_start);
      kept.push_back(left);
    }
    if (clip_end > end) {
      Clip right = clip;
      if (clip_start < start) {
        right.id = context.new_id();
        created.push_back(right.id);
      }
      right.timeline_start_ms = end;
      right.source_in_ms = clip.source_in_ms + (end - clip_start);
      kept.push_back(right);
    }
  }
  *clips_of(track) = std::move(kept);
}

/// The given track, or the main track plus every unlocked sync-locked video and audio track.
std::vector<Track*> target_tracks(ProjectDocument& document, const std::string& op,
                                  const std::optional<std::string>& id) {
  Track& first = clip_track_for(document, op, id);
  check_unlocked(op, first);
  if (id) return {&first};
  std::vector<Track*> targets;
  for (Track& track : document.tracks) {
    if (is_overlay(track)) continue;
    if (&track == &first || (is_sync_locked(track) && !is_locked(track))) targets.push_back(&track);
  }
  return targets;
}

CreatedIds remove_ranges(ProjectDocument& document, const RemoveRangesParams& p,
                         const EditContext& context) {
  const std::string op = "remove_ranges";
  const std::vector<Track*> targets = target_tracks(document, op, p.track_id.value());
  std::vector<Range> ranges;
  for (const TimeRange& range : raw(p.ranges)) {
    ranges.push_back(snap_to_clips(document, targets, {raw(range.start_ms), range.end_ms.value()}));
  }
  ranges = merge_ranges(std::move(ranges), min_duration_ms(document));
  if (const Ms duration = duration_ms(document); ranges.front().first >= duration) {
    throw OperationError(op, "nothing_to_remove",
                         "every range starts at or after the end of the project (" +
                             std::to_string(duration) + " ms)",
                         "ranges");
  }

  std::vector<std::string> edited;
  edited.reserve(targets.size());
  for (const Track* track : targets) edited.push_back(track_id(*track));
  CreatedIds created;
  Ms shift = 0;  // how far earlier ranges have already moved later content left
  for (const auto& [start, end] : ranges) {  // left to right, so new ids follow timeline order
    for (Track* track : targets) cut(*track, start - shift, end - shift, context, created);
    if (raw(p.ripple)) {
      ripple(document, op, edited, end - shift, start - end);
      shift += end - start;
    }
  }
  return created;
}

}  // namespace

OperationSpec remove_ranges_spec() {
  return edit_spec<RemoveRangesParams>(
      "remove_ranges",
      "Remove one or more time ranges of the timeline in a single step. Clips are trimmed or split "
      "at the range edges and the video inside each range is removed. Without track_id the ranges "
      "are cut from the main track and from every sync-locked video track, so the time disappears "
      "from the whole timeline. With ripple=true (default) the timeline closes up: everything "
      "starting at or after a range's end moves left by the range's length (text that starts "
      "inside a range stays where it is). All ranges are timeline times of the project as it is "
      "before this call; overlapping or touching ranges are merged. Use it for cutting silences, "
      "filler words, or any list of time ranges.",
      remove_ranges);
}

}  // namespace editor
