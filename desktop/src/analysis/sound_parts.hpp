// Reads a file's sound in parts of about a minute, cut where it is quiet (plan 15 §4.3).
#pragma once

#include <filesystem>
#include <functional>
#include <span>
#include <vector>

#include "document/document.hpp"
#include "model/stop.hpp"

namespace editor {

inline constexpr int kSoundRate = 16'000;
inline constexpr int kSamplesPerMs = kSoundRate / 1000;

struct SoundPart {
  Ms start_ms = 0;             // in the file; a multiple of 20
  std::vector<float> samples;  // kSoundRate, mono
};

/// Reads a file's sound from `from_ms` on, which is where an earlier part ended, or 0. `on_part`
/// gets each part; the next is read when it returns. Holes in the file's sound become silence.
/// Throws Stopped.
void read_sound_parts(const std::filesystem::path& media, Ms from_ms, Ms duration_ms,
                      const std::function<void(SoundPart)>& on_part,
                      const StopFlag* stop = nullptr);

/// Where to cut: the middle of the quietest 300 ms in `samples`, which begin at `start_ms`, within
/// 15 s of `mark_ms`. The one nearest to the mark if several are equally quiet. A multiple of 20,
/// as `start_ms` and `mark_ms` must be.
Ms quietest_point(std::span<const float> samples, Ms start_ms, Ms mark_ms);

}  // namespace editor
