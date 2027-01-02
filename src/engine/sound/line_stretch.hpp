// The sound of a clip whose speed changes or whose time runs backwards, with its pitch kept: short
// overlapping pieces of the file ("grains"), each moved a little so that it continues the one
// before it (plan 27 §4.7a).
#pragma once

#include <cstdint>
#include <vector>

#include "engine/sound/sound_filter.hpp"
#include "playback/audio_plan.hpp"

namespace editor {

/// Sound of a file along a clip's points, 48 kHz stereo. Quick in order, from any sample on.
class LineStretch {
 public:
  LineStretch(std::vector<SoundLine> lines, SoundSource source);
  /// `from` counts from the clip's start. Silence outside of the clip. What a start in the middle
  /// gives differs a little from playing through.
  void read(std::int64_t from, float* out, std::int64_t frames);

 private:
  struct Grain {
    std::vector<float> samples;  // without the fades; empty if it is silent
    bool backwards = false;
  };
  Grain grain(std::int64_t number, const Grain* before) const;
  /// Goes on to the sound between the middles of this grain and the next.
  void step();
  void start_at(std::int64_t number);

  std::vector<SoundLine> lines_;
  SoundSource source_;
  std::int64_t length_ = 0;     // of the clip, in samples
  std::int64_t low_ = 0;        // what may be heard of the file, in samples
  std::int64_t high_ = 0;       // not included
  std::int64_t position_ = -1;  // where the last read ended
  std::int64_t number_ = 0;     // of the grain in whose middle `between_` begins
  Grain next_;                  // the one after it
  std::vector<float> between_;  // from one middle to the next
};

}  // namespace editor
