// The FFmpeg filters that a clip's speed and sound effects are made with (plan 25 §4.1).
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "document/sound_effects.hpp"

namespace editor {

/// `delay`: how many samples late the sound comes out; a filter's must be measured.
/// `run_in`: samples to feed before what is wanted, so that the chain has settled.
struct SoundChain {
  std::string filters;
  std::int64_t delay = 0;
  std::int64_t run_in = 24000;
};

/// The speed comes first. Effects that do nothing are left out; `filters` is empty if nothing is
/// left.
SoundChain chain_of(const std::vector<SoundEffect>& effects, int speed_percent);

/// Whether an effect repeats what was heard before.
bool repeats_sound(const std::vector<SoundEffect>& effects);

}  // namespace editor
