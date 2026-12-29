#include "footage/music.hpp"

#include <algorithm>
#include <numeric>

namespace editor {
namespace {

/// The mean of the windows from `from` up to, but not including, `to`.
double mean_of(const std::vector<int>& windows, Ms from, Ms to) {
  return std::accumulate(windows.begin() + from, windows.begin() + to, 0.0) /
         static_cast<double>(to - from);
}

}  // namespace

std::optional<double> loudness_around(const LoudnessData& loudness, Ms at_ms) {
  constexpr Ms kAround = 15;
  const Ms window = at_ms / kWindowMs;
  const Ms from = std::max<Ms>(window - kAround, 0);
  const Ms to = std::min(window + kAround, static_cast<Ms>(loudness.windows.size()));
  if (from >= to) return std::nullopt;
  return mean_of(loudness.windows, from, to);
}

std::optional<double> rise_at(const LoudnessData& loudness, Ms at_ms) {
  constexpr Ms kAround = 30;
  const Ms window = at_ms / kWindowMs;
  if (window < kAround || window + kAround > static_cast<Ms>(loudness.windows.size())) {
    return std::nullopt;
  }
  return mean_of(loudness.windows, window, window + kAround) -
         mean_of(loudness.windows, window - kAround, window);
}

}  // namespace editor
