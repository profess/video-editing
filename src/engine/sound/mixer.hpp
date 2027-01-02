// Adds up the sound of all clips, for playback and export.
#pragma once

#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "engine/sound/line_stretch.hpp"
#include "engine/sound/sound_filter.hpp"
#include "engine/sound/sound_output.hpp"
#include "media/made_file.hpp"
#include "media/sound_reader.hpp"
#include "playback/audio_plan.hpp"

namespace editor {

/// The filters for the speed and the effects of an entry.
SoundChain chain_of(const AudioPlanEntry& entry);

/// One thread at a time. A file that can't be read is silent.
class Mixer {
 public:
  /// `files` by asset id. An asset without a file is silent. The made sound of a clip takes the
  /// place of its asset's file, unless it can't be read.
  Mixer(AudioPlan plan, std::map<std::string, std::filesystem::path> files, MadeByClip made = {});
  Mixer(const Mixer&) = delete;  // the limiter reads from this object
  Mixer& operator=(const Mixer&) = delete;

  /// Fills `out` with `frames` samples per channel, interleaved, from sample `from` of the
  /// project on. Quick if called in order; a jump lets effects, ducking and the limiter run in.
  void render(std::int64_t from, float* out, std::int64_t frames);

  std::int64_t total_samples() const { return plan_.total_samples; }

 private:
  struct Voice {
    std::filesystem::path file;
    std::int64_t starts_at = 0;           // the source's sample that the file begins with
    std::unique_ptr<SoundReader> reader;  // null if the file can't be read
    /// Reads from `reader`, for a clip with points; null for every other.
    std::unique_ptr<LineStretch> stretch;
    std::unique_ptr<SoundFilter> filter;  // null without effects and constant speed
  };
  /// A step of the ducking: 10 ms, counted from the project's start.
  static constexpr std::int64_t kStep = kSampleRate / 100;

  /// Opens a file for the voice, or takes an idle reader of it. Returns whether it worked.
  bool open(Voice& voice, const std::filesystem::path& file, std::int64_t starts_at);
  Voice& voice_for(const AudioPlanEntry& entry);
  TrackMix track_of(const AudioPlanEntry& entry) const;
  /// Adds the tracks that duck, or those that don't, to `out`.
  void add_tracks(bool ducked, std::int64_t from, float* out, std::int64_t frames);
  /// The sum of all before the limiter.
  void sum(std::int64_t from, float* out, std::int64_t frames);
  /// Makes the step `number` of it, in `step_`.
  void make_step(std::int64_t number);
  /// Adds up the key of the ducking and moves the gains on.
  void hear_key(std::int64_t number);

  /// How loud a ducked track is now, at the start and at the end of the step.
  struct Duck {
    double from = 1;
    double to = 1;
  };

  AudioPlan plan_;
  std::map<std::string, std::filesystem::path> files_;
  MadeByClip made_;
  std::map<std::string, Voice> voices_;  // by clip id
  std::multimap<std::filesystem::path, std::unique_ptr<SoundReader>> idle_;
  std::vector<float> block_;
  bool ducks_ = false;
  std::vector<Duck> ducking_;  // by track
  /// The last step in which the other tracks were heard.
  std::int64_t last_heard_ = 0;
  std::vector<float> step_;
  std::int64_t step_number_ = 0;
  bool stepped_ = false;
  std::unique_ptr<SoundFilter> limiter_;
};

/// The mix as a feed for SoundOutput. Each start gets a mixer of its own.
SoundFeed mixed_sound(AudioPlan plan, std::map<std::string, std::filesystem::path> files,
                      MadeByClip made = {});

}  // namespace editor
