// The volume of the whole video, after everything else (plan 25 §4.5).
#include "document/properties.hpp"
#include "operations/specs.hpp"
#include "operations/support/common.hpp"
#include "operations/support/make_spec.hpp"

namespace editor {
namespace {

using rfl::Description;

constexpr const char* kOp = "set_master_volume";

struct SetMasterVolumeParams {
  Description<"Volume of the whole video in percent; 100 is as the tracks give it.",
              IntBetween<0, 400>>
      volume_percent = IntBetween<0, 400>(100);
};

CreatedIds set_master_volume(ProjectDocument& document, const SetMasterVolumeParams& p,
                             const EditContext&) {
  const int volume = raw(p.volume_percent);
  if (volume == master_volume_percent(document)) {
    throw OperationError(kOp, "nothing_to_change", "the video has this volume already",
                         "volume_percent");
  }
  document.sound = volume == 100
                       ? std::optional<ProjectSound>()
                       : std::optional(ProjectSound{std::optional(IntBetween<0, 400>(volume))});
  return {};
}

}  // namespace

OperationSpec set_master_volume_spec() {
  return edit_spec<SetMasterVolumeParams>(
      kOp, "Set the volume of the whole video. For a loudness in LUFS use set_loudness instead.",
      set_master_volume);
}

}  // namespace editor
