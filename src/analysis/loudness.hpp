// Loudness layer: how loud each 100 ms are, with FFmpeg's ebur128 (plan 10 §4.2).
#pragma once

#include <filesystem>
#include <functional>

#include "footage/footage.hpp"
#include "model/stop.hpp"

namespace editor {

inline constexpr int kLoudnessVersion = 1;

/// `on_position` gets the time that was read. Throws Stopped.
LoudnessData measure_loudness(const std::filesystem::path& path,
                              const std::function<void(Ms)>& on_position = nullptr,
                              const StopFlag* stop = nullptr);

}  // namespace editor
