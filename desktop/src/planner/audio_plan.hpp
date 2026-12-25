// Which sound plays when (port of compositor/src/audio.ts).
#pragma once

#include <string>
#include <vector>

#include "planner/scene.hpp"

namespace editor {

inline constexpr int kSampleRate = 48'000;

/// One clip's sound. All positions are in samples at `kSampleRate`.
struct AudioPlanEntry {
  std::string clip_id;
  std::string asset_id;
  /// In the project; on a frame, as the pictures.
  std::int64_t start_sample = 0;
  /// In the file.
  std::int64_t source_start_sample = 0;
  std::int64_t length_samples = 0;
};

struct AudioPlan {
  std::vector<AudioPlanEntry> entries;
  std::int64_t total_samples = 0;
};

/// Every clip that makes sound: on a video track if its file has sound, and on audio tracks.
AudioPlan audio_plan(const ProjectDocument& document, const Facts& facts);

}  // namespace editor
