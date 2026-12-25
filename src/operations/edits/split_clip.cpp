#include "operations/specs.hpp"
#include "operations/support/common.hpp"
#include "operations/support/make_spec.hpp"

namespace editor {
namespace {

using rfl::Description;

struct SplitClipParams {
  Description<"Id of the clip to split.", std::string> clip_id;
  Description<"Timeline time (ms) to split at; must be inside the clip.", Ms> at_ms;
};

CreatedIds split_clip(ProjectDocument& document, const SplitClipParams& p,
                      const EditContext& context) {
  const std::string op = "split_clip";
  auto [track, clip] = find_clip(document, op, p.clip_id.value());
  check_unlocked(op, track);
  const Ms at = p.at_ms.value();
  if (at <= clip.timeline_start_ms || at >= end_ms(clip)) {
    throw OperationError(op, "outside_clip",
                         "at_ms must be strictly inside the clip (" +
                             std::to_string(clip.timeline_start_ms) + "-" +
                             std::to_string(end_ms(clip)) + " ms)",
                         "at_ms");
  }
  const Ms offset = at - clip.timeline_start_ms;
  check_min_duration(document, op, offset, "at_ms");
  check_min_duration(document, op, end_ms(clip) - at, "at_ms");

  Clip right = clip;
  right.id = context.new_id();
  right.timeline_start_ms = at;
  right.source_in_ms += offset;
  clip.source_out_ms = clip.source_in_ms + offset;
  CreatedIds created = {right.id};
  clips_of(track)->push_back(std::move(right));
  return created;
}

}  // namespace

OperationSpec split_clip_spec() {
  return edit_spec<SplitClipParams>(
      "split_clip",
      "Split a clip into two adjacent clips at a timeline time. The left half keeps the original "
      "id; the right half gets a new id, which is returned.",
      split_clip);
}

}  // namespace editor
