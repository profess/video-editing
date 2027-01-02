#include "operations/support/processing_common.hpp"

namespace editor {

bool takes_picture_processing(const Track& track, const AssetInfo& asset) {
  return is_video(track) && asset.has_video && !asset.is_still;
}

Processing fitting_processing(Processing wanted, const Processing& had, const Track& track,
                              const AssetInfo& asset, bool can_smooth_motion) {
  if (!takes_picture_processing(track, asset)) {
    wanted = {.isolate_voice_percent = wanted.isolate_voice_percent};
  }
  if (!asset.has_audio) wanted.isolate_voice_percent = std::optional<IntBetween<1, 100>>();
  if (!can_smooth_motion && !had.smooth_motion.value())
    wanted.smooth_motion = std::optional<bool>();
  return wanted;
}

}  // namespace editor
