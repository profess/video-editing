// Motion layer: how much the picture changes in each 100 ms, with FFmpeg's scdet (plan 10 §4.2).
#pragma once

#include <filesystem>
#include <functional>
#include <vector>

#include "footage/footage.hpp"
#include "model/stop.hpp"

namespace editor {

inline constexpr int kMotionVersion = 1;

/// `on_position` gets the time that was read. Throws Stopped.
MotionData measure_motion(const std::filesystem::path& path,
                          const std::function<void(Ms)>& on_position = nullptr,
                          const StopFlag* stop = nullptr);

/// The median of each value and its two neighbours: without the jump at a cut.
std::vector<int> without_cuts(const std::vector<int>& windows);

}  // namespace editor
