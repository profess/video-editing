// Frame numbers and times. Whole numbers only; halves go up, as in the web app.
#pragma once

#include <cstdint>

#include "document/timeline.hpp"

namespace editor {

/// Frames per second as a fraction.
struct Rate {
  std::int64_t num = 0;
  std::int64_t den = 1;
};

/// a / b for a >= 0 and b > 0; halves go up.
constexpr std::int64_t divide(std::int64_t a, std::int64_t b) { return (2 * a + b) / (2 * b); }

/// The project frame closest to a time.
constexpr std::int64_t project_frame(Ms ms, int fps) { return divide(ms * fps, 1000); }

/// When a project frame begins.
constexpr Ms frame_time(std::int64_t frame, int fps) { return divide(frame * 1000, fps); }

/// Works for negative times too, which drags pass through.
constexpr Ms snap_to_frame(Ms ms, int fps) {
  return ms < 0 ? -snap_to_frame(-ms, fps) : frame_time(project_frame(ms, fps), fps);
}

int fps_of(const ProjectDocument& document);

/// How many frames the project has.
std::int64_t frame_count(const ProjectDocument& document);

}  // namespace editor
