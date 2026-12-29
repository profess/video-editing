// Beats layer: the beats of a song, after Ellis, "Beat Tracking by Dynamic Programming" (2007), as
// in librosa (ISC licence), with more weight on the bass (plan 10 §4.2).
#pragma once

#include <filesystem>
#include <functional>
#include <vector>

#include "footage/footage.hpp"
#include "model/stop.hpp"

namespace editor {

inline constexpr int kBeatsVersion = 1;

/// How much begins to sound in each 10 ms, by itself and in the bass.
struct Onsets {
  std::vector<double> all;
  std::vector<double> bass;
};

/// `on_position` gets the time that was read. Throws Stopped.
BeatsData detect_beats(const std::filesystem::path& path, Ms duration_ms,
                       const std::function<void(Ms)>& on_position = nullptr,
                       const StopFlag* stop = nullptr);

BeatsData track_beats(const Onsets& onsets);

}  // namespace editor
