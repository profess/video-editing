// Shots layer: cuts found by FFmpeg's scdet, then shots of 1 to 10 s that cover the asset.
#pragma once

#include <filesystem>
#include <vector>

#include "agent/stop.hpp"
#include "footage/footage.hpp"

namespace editor {

inline constexpr int kShotsVersion = 1;

ShotsData detect_shots(const std::filesystem::path& path, Ms duration_ms,
                       const StopFlag* stop = nullptr);

/// Contiguous shots over [0, duration): a shot under 1 s joins the previous one (the next one if
/// it is the first), then a shot over 10 s is split evenly.
ShotsData build_shots(std::vector<Ms> cuts, Ms duration_ms);

}  // namespace editor
