// Adds up the sound of all clips, for playback and export.
#pragma once

#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <string>

#include "engine/sound/line_stretch.hpp"
#include "engine/sound/sound_output.hpp"
#include "media/sound_reader.hpp"
#include "playback/audio_plan.hpp"

namespace editor {

/// One thread at a time. A file that can't be read is silent.
class Mixer {
 public:
  /// `files` by asset id. An asset without a file is silent.
  Mixer(AudioPlan plan, std::map<std::string, std::filesystem::path> files);

  /// Fills `out` with `frames` samples per channel, interleaved, from sample `from` of the
  /// project on. Quick if called in order.
  void render(std::int64_t from, float* out, std::int64_t frames);

  std::int64_t total_samples() const { return plan_.total_samples; }

 private:
  struct Voice {
    std::string asset_id;
    std::unique_ptr<SoundReader> reader;  // null if the file can't be read
    /// Reads from `reader`, for a clip with points.
    std::unique_ptr<LineStretch> stretch;
  };
  Voice& voice_for(const AudioPlanEntry& entry);

  AudioPlan plan_;
  std::map<std::string, std::filesystem::path> files_;
  std::map<std::string, Voice> voices_;                            // by clip id
  std::multimap<std::string, std::unique_ptr<SoundReader>> idle_;  // by asset id
  std::vector<float> block_;
};

/// The mix as a feed for SoundOutput. Each start gets a mixer of its own.
SoundFeed mixed_sound(AudioPlan plan, std::map<std::string, std::filesystem::path> files);

}  // namespace editor
