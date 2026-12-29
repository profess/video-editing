#include "document/properties.hpp"
#include "operations/specs.hpp"
#include "operations/support/common.hpp"
#include "operations/support/make_spec.hpp"

namespace editor {
namespace {

using rfl::DefaultVal;
using rfl::Description;

struct TrimClipParams {
  Description<"Id of the clip to trim.", std::string> clip_id;
  Description<"New source in point (ms). Omit to keep.", std::optional<Ms>> source_in_ms;
  Description<"New source out point (ms). Omit to keep.", std::optional<Ms>> source_out_ms;
  DefaultVal<Description<"Shift later items by the change in duration.", bool>> ripple;
};

CreatedIds trim_clip(ProjectDocument& document, const TrimClipParams& p,
                     const EditContext& context) {
  const std::string op = "trim_clip";
  auto [track, clip] = find_clip(document, op, p.clip_id.value());
  check_unlocked(op, track);
  const Ms new_in = p.source_in_ms.value().value_or(clip.source_in_ms);
  const Ms new_out = p.source_out_ms.value().value_or(clip.source_out_ms);
  if (new_in == clip.source_in_ms && new_out == clip.source_out_ms) {
    throw OperationError(op, "nothing_to_change", "give a new source_in_ms or source_out_ms");
  }
  const AssetInfo* asset = find_asset(context.assets, clip.asset_id);
  if (!asset) {
    throw OperationError(op, "asset_not_found", "asset " + clip.asset_id + " is missing");
  }
  if (new_in < 0 || new_out > asset->duration_ms || new_in >= new_out) {
    throw OperationError(
        op, "source_range_invalid",
        "source range must satisfy 0 <= in < out <= " + std::to_string(asset->duration_ms) + " ms",
        p.source_in_ms.value() ? "source_in_ms" : "source_out_ms");
  }
  Clip trimmed = clip;
  set_source_range(trimmed, new_in, new_out);
  check_min_duration(document, op, duration_ms(trimmed), "source_out_ms");
  if (raw(p.ripple)) {
    ripple(document, op, {track_id(track)}, end_ms(clip), duration_ms(trimmed) - duration_ms(clip));
  }
  clip = std::move(trimmed);
  if (!raw(p.ripple)) check_overlap(op, track, clip, "source_out_ms");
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
