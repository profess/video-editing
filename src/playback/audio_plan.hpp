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
  /// In the file, where the entry begins.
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
  /// Samples of the file for each one that is heard: 2 at 200 % speed. 1 with `lines`.
  double rate = 1;
  std::vector<SoundEffect> effects = {};
  /// Nothing earlier in the file may come back in an echo: where the unbroken row of clips that
  /// this one goes on from begins (plan 25 §4.2).
  std::int64_t source_from_sample = 0;
  /// From the pan: how loud each side is.
  double left = 1;
  double right = 1;
  Channels channels = Channels::make<"stereo">();
  /// In `AudioPlan::tracks`. One that isn't there has the usual values.
  int track = 0;
};

/// The sound of a whole track, on top of that of its clips.
struct TrackMix {
  double volume = 1;
  double left = 1;
  double right = 1;
  /// How loud it still is while other tracks are heard; 1 if it doesn't duck.
  double ducked = 1;
};

/// How loud sample `at` of the entry is, `at` counted from its start.
double gain_at(const AudioPlanEntry& entry, std::int64_t at);
/// Whether it plays just as in the file.
bool is_unchanged(const AudioPlanEntry& entry);

struct AudioPlan {
  std::vector<AudioPlanEntry> entries;
  std::int64_t total_samples = 0;
  /// One for each track of the document.
  std::vector<TrackMix> tracks = {};
  double master = 1;
};

/// Every clip that makes sound: on a video track if its file has sound, and on audio tracks.
AudioPlan audio_plan(const ProjectDocument& document, const Facts& facts);

}  // namespace editor
