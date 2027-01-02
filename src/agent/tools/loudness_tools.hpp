// Bringing clips to the same loudness, and the whole video to a target (plan 25 §4.6).
#pragma once

#include <optional>
#include <string>
#include <vector>

#include "agent/tools/planned_edits.hpp"

namespace editor {

inline constexpr int kSpeechLufs = -16;
inline constexpr int kVideoLufs = -14;

/// How loud the whole video is, in tenths of LUFS. An estimate: effects, pan, ducking and the
/// limiter don't count. Null if nothing is heard, or if files aren't measured yet.
std::optional<int> loudness_now(const ProjectDocument& document, const FootageIndexes& indexes);

/// The volume of the whole video that gives `target_lufs`.
PlannedEdit plan_loudness(const ProjectDocument& document, const FootageIndexes& indexes,
                          int target_lufs);

/// Volumes that make these clips equally loud; without ids, all clips of the main track with
/// speech.
PlannedEdit plan_levels(const ProjectDocument& document, const FootageIndexes& indexes,
                        const std::vector<std::string>& clip_ids, int target_lufs);

/// `level_clips` and `set_loudness`.
PlannedEditTool level_clips_tool();
PlannedEditTool set_loudness_tool();

}  // namespace editor
