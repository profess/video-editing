#include "document/properties.hpp"
#include "document/time_map.hpp"
#include "operations/specs.hpp"
#include "operations/support/common.hpp"
#include "operations/support/make_spec.hpp"
#include "operations/support/placement.hpp"

namespace editor {
namespace {

using rfl::DefaultVal;
using rfl::Description;

struct TrimClipParams {
  Description<"Id of the clip to trim.", std::string> clip_id;
  Description<"New source in point (ms). Omit to keep.", std::optional<Ms>> source_in_ms;
  Description<"New source out point (ms). Omit to keep.", std::optional<Ms>> source_out_ms;
  Description<
      "Instead of source times, for every clip: the timeline time (ms) where what is kept begins. "
      "The clip still starts where it was.",
      std::optional<Ms>>
      new_start_ms;
  Description<"The timeline time (ms) where what is kept ends.", std::optional<Ms>> new_end_ms;
  DefaultVal<Description<"Shift later items by the change in duration.", bool>> ripple;

  void check(const std::string& op) const {
    const bool source = source_in_ms.value() || source_out_ms.value();
    const bool timeline = new_start_ms.value() || new_end_ms.value();
    if (!source || !timeline) return;
    throw OperationError(op, "params_invalid",
                         "give source times or new_start_ms and new_end_ms, not both",
                         new_start_ms.value() ? "new_start_ms" : "new_end_ms");
  }
};

/// What lies between two timeline times, from the clip's start on.
Clip kept_part(const std::string& op, const Clip& clip, const TrimClipParams& p) {
  const Ms start = p.new_start_ms.value().value_or(clip.timeline_start_ms);
  const Ms end = p.new_end_ms.value().value_or(end_ms(clip));
  const char* field = p.new_start_ms.value() ? "new_start_ms" : "new_end_ms";
  if (start < clip.timeline_start_ms || end > end_ms(clip) || start >= end) {
    throw OperationError(op, has_time_map(clip) ? "time_map_fixed" : "outside_clip",
                         "new_start_ms and new_end_ms must be inside the clip (" +
                             std::to_string(clip.timeline_start_ms) + "-" +
                             std::to_string(end_ms(clip)) + " ms); it can only get shorter",
                         start < clip.timeline_start_ms || start >= end ? field : "new_end_ms");
  }
  if (start == clip.timeline_start_ms && end == end_ms(clip)) {
    throw OperationError(op, "nothing_to_change", "the clip starts and ends there already");
  }
  Clip kept = piece(clip, start, end);
  kept.timeline_start_ms = clip.timeline_start_ms;
  return kept;
}

/// With another source range.
Clip with_source(const std::string& op, const Clip& clip, const TrimClipParams& p,
                 const EditContext& context) {
  const Ms new_in = p.source_in_ms.value().value_or(clip.source_in_ms);
  const Ms new_out = p.source_out_ms.value().value_or(clip.source_out_ms);
  if (new_in == clip.source_in_ms && new_out == clip.source_out_ms) {
    throw OperationError(op, "nothing_to_change", "give a new source_in_ms or source_out_ms");
  }
  const char* field = p.source_in_ms.value() ? "source_in_ms" : "source_out_ms";
  if (has_time_map(clip)) {
    throw OperationError(op, "time_map_fixed",
                         "source times don't say where clip " + clip.id +
                             " is cut, because its speed changes; use new_start_ms and new_end_ms",
                         field);
  }
  const AssetInfo* asset = find_asset(context.assets, clip.asset_id);
  if (!asset) {
    throw OperationError(op, "asset_not_found", "asset " + clip.asset_id + " is missing");
  }
  check_source_range(op, *asset, new_in, new_out, field);
  Clip trimmed = clip;
  set_source_range(trimmed, new_in, new_out);
  return trimmed;
}

CreatedIds trim_clip(ProjectDocument& document, const TrimClipParams& p,
                     const EditContext& context) {
  const std::string op = "trim_clip";
  auto [track, clip] = find_clip(document, op, p.clip_id.value());
  check_unlocked(op, track);
  const bool by_timeline = p.new_start_ms.value() || p.new_end_ms.value();
  const std::string field = by_timeline ? "new_end_ms" : "source_out_ms";
  Clip trimmed = by_timeline ? kept_part(op, clip, p) : with_source(op, clip, p, context);
  check_min_duration(document, op, duration_ms(trimmed), field);
  if (raw(p.ripple)) {
    ripple(document, op, {track_id(track)}, end_ms(clip), duration_ms(trimmed) - duration_ms(clip));
  }
  clip = std::move(trimmed);
  if (!raw(p.ripple)) check_overlap(op, track, clip, field);
  return {};
}

}  // namespace

OperationSpec trim_clip_spec() {
  return edit_spec<TrimClipParams>(
      "trim_clip",
      "Change which part of the source a clip uses. The clip keeps its timeline start; its "
      "duration changes. With ripple=true, everything starting at or after the clip's old end, on "
      "its track and on every sync-locked track, shifts by the change in duration (left when "
      "shorter). Example: trimming the first 5 s off a clip = source_in_ms + 5000 with "
      "ripple=true.",
      trim_clip);
}

}  // namespace editor
