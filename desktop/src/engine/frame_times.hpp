// Which frame of a file belongs to a time, for files whose real frame times can be uneven.
#pragma once

#include <cstdint>

namespace editor {

/// Frames per second as a fraction.
struct Rate {
  std::int64_t num = 0;
  std::int64_t den = 1;
};

/// The frame number at a time, rounded; halves go up. Times are in µs from the file's start.
std::int64_t frame_at(std::int64_t us, Rate rate);

/// When a frame would be shown if the file had an even rate.
std::int64_t frame_time_us(std::int64_t frame, Rate rate);

/// The even-rate time of the frame at `us`. The picture to show is the one whose own time is
/// closest to it (plans/12 D12).
std::int64_t nominal_time_us(std::int64_t us, Rate rate);

}  // namespace editor
