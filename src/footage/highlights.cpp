#include "footage/highlights.hpp"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace editor {
namespace {

/// 0 at the 10th percentile, 1 at the 99th, at most 2, so that the best of a long file still
/// differ. All 0 if there is nearly no difference.
std::vector<double> stretch(const std::vector<int>& windows) {
  std::vector<double> result(windows.size());
  if (windows.empty()) return result;
  std::vector<int> sorted = windows;
  std::ranges::sort(sorted);
  const auto percentile = [&](std::size_t percent) {  // the nearest rank
    return sorted[std::max<std::size_t>((percent * sorted.size() + 99) / 100, 1) - 1];
  };
  constexpr int kNoDifference = 10;  // 1 LU, or 0.1 % of the picture
  const int low = percentile(10);
  const int range = percentile(99) - low;
  if (range < kNoDifference) return result;
  std::ranges::transform(windows, result.begin(), [&](int value) {
    return std::clamp(static_cast<double>(value - low) / range, 0.0, 2.0);
  });
  return result;
}

/// The mean of each value and two on each side, fewer at the ends.
std::vector<double> smooth(const std::vector<double>& values) {
  std::vector<double> result(values.size());
  for (std::size_t i = 0; i < values.size(); ++i) {
    const std::size_t from = i < 2 ? 0 : i - 2;
    const std::size_t to = std::min(i + 3, values.size());
    result[i] = std::accumulate(values.begin() + static_cast<std::ptrdiff_t>(from),
                                values.begin() + static_cast<std::ptrdiff_t>(to), 0.0) /
                static_cast<double>(to - from);
  }
  return result;
}

}  // namespace

std::vector<Highlight> find_highlights(const AssetInfo& asset, const FootageLayers& layers,
                                       Ms min_gap_ms, std::size_t limit) {
  constexpr double kNoise = 0.05;
  constexpr Ms kAround = 1500;
  const LoudnessData* loudness = ready(layers.loudness);
  const MotionData* motion = ready(layers.motion);
  const std::vector<double> loud = stretch(loudness ? loudness->windows : std::vector<int>());
  const std::vector<double> moving = stretch(motion ? motion->windows : std::vector<int>());
  std::vector<double> levels(std::min(std::max(loud.size(), moving.size()),
                                      static_cast<std::size_t>(asset.duration_ms / kWindowMs)));
  for (std::size_t i = 0; i < levels.size(); ++i) {
    levels[i] = ((i < loud.size() ? loud[i] : 0) + (i < moving.size() ? moving[i] : 0)) / 2;
  }
  const std::vector<double> scores = smooth(levels);

  std::vector<std::size_t> order(scores.size());
  std::iota(order.begin(), order.end(), 0);
  std::ranges::stable_sort(order, std::ranges::greater(), [&](std::size_t i) { return scores[i]; });
  std::vector<Highlight> found;
  for (const std::size_t window : order) {
    if (found.size() >= limit || scores[window] < kNoise) break;
    const Ms at = static_cast<Ms>(window) * kWindowMs + kWindowMs / 2;
    const bool close = std::ranges::any_of(
        found, [&](const Highlight& other) { return std::abs(other.at_ms - at) < min_gap_ms; });
    if (close) continue;
    found.push_back({.asset_id = asset.id,
                     .at_ms = at,
                     .source_in_ms = std::max<Ms>(at - kAround, 0),
                     .source_out_ms = std::min(at + kAround, asset.duration_ms),
                     .score = scores[window]});
  }
  return found;
}

}  // namespace editor
