// Pixels, snapping and ruler steps (port of the web app's geometry.ts).
#pragma once

#include <optional>
#include <string_view>
#include <vector>

#include "document/timeline.hpp"

namespace editor {

struct SnapContext {
  int fps = 60;
  double px_per_second = 40;
  /// Times that attract an edge within 8 pixels. Empty when snapping is off; times always go to
  /// whole frames.
  std::vector<Ms> targets;
};

double to_px(Ms ms, double px_per_second);
Ms to_ms(double px, double px_per_second);

/// 0, the playhead if given, and every edge of a clip or text except the excluded one's.
std::vector<Ms> snap_targets(const ProjectDocument& document, std::optional<Ms> playhead,
                             std::string_view excluded = {});

Ms snap_edge(Ms at, const SnapContext& context);
/// Snaps a block that moves as a whole by whichever edge is closer to a target.
Ms snap_block(Ms start, Ms duration, const SnapContext& context);
/// Where the playhead goes: within the project, at a target or else on a frame.
Ms scrub_time(Ms at, Ms duration, const SnapContext& context);

/// The time between two labels of the ruler.
Ms tick_step(double px_per_second);

}  // namespace editor
