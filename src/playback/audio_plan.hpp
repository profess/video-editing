// Which sound plays when.
#pragma once

#include <string>
#include <vector>

#include "playback/scene.hpp"

namespace editor {

inline constexpr int kSampleRate = 48'000;

/// A part of a clip whose speed changes, in ms: from the clip's start, and in the file.
struct SoundLine {
  Ms at_ms = 0;
  Ms end_ms = 0;
  Ms source_ms = 0;
  Ms source_end_ms = 0;
  /// False for a freeze, and where it is too slow or too fast to be heard.
  bool heard = false;
};

/// One clip's sound. All positions are in samples at `kSampleRate`.
struct AudioPlanEntry {
  std::string clip_id;
  std::string asset_id;
  /// In the project; on a frame, as the pictures.
  std::int64_t start_sample = 0;
  /// In the file.
  std::int64_t source_start_sample = 0;
  std::int64_t length_samples = 0;
  double gain = 1;
  std::int64_t fade_in_samples = 0;
  std::int64_t fade_out_samples = 0;
  /// Where it overlaps the clip before it, and the one after it.
  std::int64_t crossfade_in_samples = 0;
  std::int64_t crossfade_out_samples = 0;
  /// Of the animated volume, in percent at times of the file. `gain` is 1 then.
  std::vector<Keyframe> volume = {};
  /// Of a clip with points, without gaps; `source_start_sample` is where the first one begins.
  /// Empty for every other clip.
  std::vector<SoundLine> lines = {};
};

/// How loud sample `at` of the entry is, `at` counted from its start.
double gain_at(const AudioPlanEntry& entry, std::int64_t at);
/// Whether it plays just as in the file.
bool is_unchanged(const AudioPlanEntry& entry);

struct AudioPlan {
  std::vector<AudioPlanEntry> entries;
  std::int64_t total_samples = 0;
};

/// Every clip that makes sound: on a video track if its file has sound, and on audio tracks.
AudioPlan audio_plan(const ProjectDocument& document, const Facts& facts);

}  // namespace editor
