// Which picture of its file a clip shows at a frame of the project, at every speed and in both
// directions. Playback and the tools that place something at a cut of the file must agree on it.
#pragma once

#include <cstdint>
#include <vector>

#include "document/rate.hpp"
#include "document/time_map.hpp"

namespace editor {

/// A moment of a clip with points.
struct Moment {
  std::vector<TimeLine> lines;
  std::size_t line = 0;
  /// Since the clip's start, in ms times fps: whole at every frame.
  std::int64_t scaled = 0;
  int round = 0;

  const TimeLine& now() const { return lines[line]; }
};
/// So many frames of the project after the clip's first one.
Moment moment_after(const Clip& clip, std::int64_t frames, int fps);

/// The number of the file's picture that is shown then, not limited to the pictures there are.
std::int64_t picture_after(const Clip& clip, std::int64_t frames, int fps, const Rate& rate);

/// On how many frames of the project the clip itself is shown, without its transitions.
std::int64_t frames_of(const Clip& clip, int fps);

}  // namespace editor
