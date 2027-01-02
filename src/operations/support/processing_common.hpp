// Which processing of files fits which clip: one answer for setting, copying and another file.
#pragma once

#include "operations/operation.hpp"

namespace editor {

/// Moving pictures on a video track.
bool takes_picture_processing(const Track& track, const AssetInfo& asset);

/// Of `wanted`, what a clip on this track with this file can have. Smooth motion that `had` doesn't
/// have is new, so this Mac must be able to make it.
Processing fitting_processing(Processing wanted, const Processing& had, const Track& track,
                              const AssetInfo& asset, bool can_smooth_motion);

}  // namespace editor
