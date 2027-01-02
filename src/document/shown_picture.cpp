#include "document/shown_picture.hpp"

#include <algorithm>

#include "document/properties.hpp"

namespace editor {
namespace {

/// For a clip with points (plan 27 §4.7).
std::int64_t picture_on_lines(const Clip& clip, std::int64_t frames, int fps, const Rate& rate) {
  /// The picture nearest to `part / whole` ms. The products don't fit into 64 bits.
  const auto nearest = [&](__int128 part, __int128 whole) {
    const __int128 a = std::max<__int128>(part, 0) * rate.num;
    const __int128 b = whole * 1000 * rate.den;
    return static_cast<std::int64_t>((2 * a + b) / (2 * b));
  };
  const Moment moment = moment_after(clip, frames, fps);
  const TimeLine& line = moment.now();
  const std::int64_t whole = line.length() * fps;
  const __int128 part = static_cast<__int128>(line.source_ms) * whole +
                        static_cast<__int128>(line.source_end_ms - line.source_ms) *
                            (moment.scaled - line.at_ms * fps);
  std::int64_t shown = nearest(part, whole);
  const bool only_freeze = std::ranges::all_of(moment.lines, [&](const TimeLine& l) {
    return l.stands_still() && l.source_ms == line.source_ms;
  });
  if (only_freeze) return line.source_ms == clip.source_out_ms ? shown - 1 : shown;
  // A range ends before its out point, so backwards it begins one picture before it.
  if (line.goes_down()) --shown;
  const bool inside = frames >= 0 && frames < frames_of(clip, fps);
  if (inside || line.stands_still()) {
    const std::int64_t first = nearest(clip.source_in_ms, 1);
    shown = std::clamp(shown, first, std::max(first, nearest(clip.source_out_ms, 1) - 1));
  }
  return shown;
}

}  // namespace

Moment moment_after(const Clip& clip, std::int64_t frames, int fps) {
  Moment moment{.lines = lines_of(clip), .scaled = frames * 1000};
  while (moment.line + 1 < moment.lines.size() && moment.scaled >= moment.now().end_ms * fps) {
    ++moment.line;
  }
  if (moment.now().jump) {  // it shows where it leads to
    ++moment.line;
    moment.scaled = moment.now().at_ms * fps;
  }
  for (std::size_t i = 0; i < moment.line; ++i) moment.round += moment.lines[i].jump ? 1 : 0;
  return moment;
}

std::int64_t picture_after(const Clip& clip, std::int64_t frames, int fps, const Rate& rate) {
  if (has_time_map(clip)) return picture_on_lines(clip, frames, fps, rate);
  // From the clip's start, so that its first frame is its in point (DECISIONS 018).
  const std::int64_t hundredths =
      clip.source_in_ms * fps * 100 + frames * 1000 * speed_percent(clip);
  return divide(hundredths * rate.num, std::int64_t{100'000} * fps * rate.den);
}

std::int64_t frames_of(const Clip& clip, int fps) {
  return divide(end_ms(clip) * fps, 1000) - divide(clip.timeline_start_ms * fps, 1000);
}

}  // namespace editor
