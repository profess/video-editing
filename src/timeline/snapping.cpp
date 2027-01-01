#include "timeline/snapping.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>

#include "playback/frames.hpp"

namespace editor {
namespace {

constexpr double kThresholdPx = 8;
constexpr double kMinTickPx = 72;

/// The closest target within reach, as the distance to move, or null.
std::optional<Ms> pull(Ms at, const SnapContext& context) {
  const double limit = kThresholdPx * 1000 / context.px_per_second;
  std::optional<Ms> best;
  for (const Ms target : context.targets) {
    const Ms distance = target - at;
    if (static_cast<double>(std::abs(distance)) > limit) continue;
    if (!best || std::abs(distance) < std::abs(*best)) best = distance;
  }
  return best;
}

}  // namespace

double to_px(Ms ms, double px_per_second) { return static_cast<double>(ms) * px_per_second / 1000; }

Ms to_ms(double px, double px_per_second) {
  return static_cast<Ms>(std::llround(px * 1000 / px_per_second));
}

std::vector<Ms> snap_targets(const ProjectDocument& document, std::optional<Ms> playhead,
                             std::string_view excluded) {
  std::vector<Ms> targets = {0};
  if (playhead) targets.push_back(*playhead);
  const auto add = [&](const auto& items) {
    for (const auto& item : items) {
      if (item.id == excluded) continue;
      targets.push_back(item.timeline_start_ms);
      targets.push_back(end_ms(item));
    }
  };
  for (const Track& track : document.tracks) {
    if (const auto* clips = clips_of(track)) add(*clips);
    if (const auto* items = items_of(track)) add(*items);
    add(shapes_of(track));
  }
  std::ranges::sort(targets);
  targets.erase(std::ranges::unique(targets).begin(), targets.end());
  return targets;
}

Ms snap_edge(Ms at, const SnapContext& context) {
  if (const auto distance = pull(at, context)) return at + *distance;
  return snap_to_frame(at, context.fps);
}

Ms snap_block(Ms start, Ms duration, const SnapContext& context) {
  const auto by_start = pull(start, context);
  const auto by_end = pull(start + duration, context);
  if (!by_start && !by_end) return snap_to_frame(start, context.fps);
  if (!by_end || (by_start && std::abs(*by_start) <= std::abs(*by_end))) return start + *by_start;
  return start + *by_end;
}

Ms scrub_time(Ms at, Ms duration, const SnapContext& context) {
  return std::clamp<Ms>(snap_edge(std::clamp<Ms>(at, 0, duration), context), 0, duration);
}

Ms tick_step(double px_per_second) {
  constexpr std::array<Ms, 16> kSteps = {100,     250,       500,       1'000,    2'000,   5'000,
                                         10'000,  15'000,    30'000,    60'000,   120'000, 300'000,
                                         600'000, 1'200'000, 1'800'000, 3'600'000};
  for (const Ms step : kSteps) {
    if (to_px(step, px_per_second) >= kMinTickPx) return step;
  }
  return kSteps.back();
}

}  // namespace editor
