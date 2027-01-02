// Shots layer: cuts found by FFmpeg's scdet, then shots of 1 to 10 s that cover the asset.
#pragma once

#include <filesystem>
#include <functional>
#include <vector>

#include "footage/footage.hpp"
#include "model/stop.hpp"

namespace editor {

inline constexpr int kShotsVersion = 2;

/// The times of the first pictures after hard cuts. Compares the keyframes first, and all pictures
/// only where those say that there may be a cut. `on_progress` gets 0 to 1.
std::vector<Ms> detect_cuts(const std::filesystem::path& path, Ms duration_ms,
                            const std::function<void(double)>& on_progress = nullptr,
                            const StopFlag* stop = nullptr);
/// Shots made from these cuts.
ShotsData detect_shots(const std::filesystem::path& path, Ms duration_ms,
                       const std::function<void(double)>& on_progress = nullptr,
                       const StopFlag* stop = nullptr);

/// A picture that can be decoded without the ones before it.
struct KeyPicture {
  Ms at_ms = 0;
  /// How much it differs from the keyframe before it, 0 to 100.
  double difference = 0;
};

/// A part of the file that may have cuts: after `start_ms`, up to and including `end_ms`.
struct Stretch {
  /// The keyframe before `start_ms`. scdet compares differences, so what it says about the first
  /// pictures it gets means nothing.
  Ms read_from_ms = 0;
  Ms start_ms = 0;
  Ms end_ms = 0;
  bool operator==(const Stretch&) const = default;
};

/// Where to look at every picture: between keyframes that differ or are far apart.
std::vector<Stretch> choose_stretches(const std::vector<KeyPicture>& keyframes, Ms duration_ms);

/// Contiguous shots over [0, duration): a shot under 1 s joins the previous one (the next one if
/// it is the first), then a shot over 10 s is split evenly.
ShotsData build_shots(std::vector<Ms> cuts, Ms duration_ms);

}  // namespace editor
