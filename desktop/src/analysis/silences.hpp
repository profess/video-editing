// Silences layer: at least half a second below -35 dB, found by FFmpeg's silencedetect.
#pragma once

#include <filesystem>

#include "agent/stop.hpp"
#include "footage/footage.hpp"

namespace editor {

inline constexpr int kSilencesVersion = 1;

SilencesData detect_silences(const std::filesystem::path& path, Ms duration_ms,
                             const StopFlag* stop = nullptr);

}  // namespace editor
