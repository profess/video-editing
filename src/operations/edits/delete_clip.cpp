#include "operations/specs.hpp"
#include "operations/support/common.hpp"
#include "operations/support/make_spec.hpp"

namespace editor {
namespace {

using rfl::DefaultVal;
using rfl::Description;

struct DeleteClipParams {
  Description<"Id of the clip to delete.", std::string> clip_id;
  DefaultVal<Description<"Close the gap left by the deleted clip.", bool>> ripple;
};

CreatedIds delete_clip(ProjectDocument& document, const DeleteClipParams& p, const EditContext&) {
  const std::string op = "delete_clip";
  Track& track = find_clip(document, op, p.clip_id.value()).track;
  check_unlocked(op, track);
  const Clip clip = take(*clips_of(track), p.clip_id.value());
  if (raw(p.ripple)) {
    ripple(document, op, {track_id(track)}, end_ms(clip), -duration_ms(clip));
  }
  return {};
}

}  // namespace

OperationSpec delete_clip_spec() {
  return edit_spec<DeleteClipParams>(
      "delete_clip",
      "Remove a clip from its track. With ripple=true, everything that starts at or after the "
      "deleted clip's end, on its track and on every sync-locked track, moves left by its "
      "duration, closing the gap.",
      delete_clip);
}

}  // namespace editor
