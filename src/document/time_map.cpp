#include "document/time_map.hpp"

#include <algorithm>
#include <cstdlib>

#include "document/properties.hpp"

namespace editor {
namespace {

using Points = std::vector<TimePoint>;

const Points* points_of(const Clip& clip) {
  const std::optional<Retime>& retime = clip.retime.value();
  if (!retime || !retime->points.value()) return nullptr;
  return &*retime->points.value();
}

bool is_jump(const TimePoint& point) { return point.jump.value().value_or(false); }

Ms source_on(const TimeLine& line, Ms at) {
  return divide(line.source_ms * (line.end_ms - at) + line.source_end_ms * (at - line.at_ms),
                line.length());
}

/// When a line that isn't flat reaches a source time on it.
Ms time_on(const TimeLine& line, Ms source) {
  return line.at_ms + divide(std::abs(source - line.source_ms) * line.length(),
                             std::abs(line.source_end_ms - line.source_ms));
}

Points points_from(const std::vector<TimeLine>& lines) {
  Points points;
  for (const TimeLine& line : lines) {
    TimePoint point{.at_ms = line.at_ms, .source_ms = line.source_ms};
    if (line.jump) point.jump = std::optional(true);
    points.push_back(point);
  }
  points.push_back({.at_ms = lines.back().end_ms, .source_ms = lines.back().source_end_ms});
  return points;
}

/// Without the points that lie exactly on the line between their neighbours.
Points without_needless(const Points& points) {
  Points kept = {points.front()};
  for (std::size_t i = 1; i + 1 < points.size(); ++i) {
    const TimePoint& before = kept.back();
    const TimePoint& point = points[i];
    const TimePoint& after = points[i + 1];
    const bool on_line = (point.source_ms - before.source_ms) * (after.at_ms - before.at_ms) ==
                         (after.source_ms - before.source_ms) * (point.at_ms - before.at_ms);
    if (!on_line || is_jump(before) || is_jump(point)) kept.push_back(point);
  }
  kept.push_back(points.back());
  return kept;
}

/// The whole percent at which `source` lasts `length`; null if there is none.
std::optional<int> whole_speed(Ms source, Ms length, int before) {
  if (source == 0) return std::nullopt;
  if (before != 100 && fits_speed(source, length, before)) return before;
  const Ms speed = divide(source * 100, length);
  if (speed < kLeastSpeed || speed > kMostSpeed) return std::nullopt;
  if (timeline_length(source, static_cast<int>(speed)) != length) return std::nullopt;
  return static_cast<int>(speed);
}

}  // namespace

bool has_time_map(const Clip& clip) { return points_of(clip) != nullptr; }

std::vector<TimeLine> lines_of(const Clip& clip) {
  const Points* points = points_of(clip);
  if (!points) {
    return {{.end_ms = duration_ms(clip),
             .source_ms = clip.source_in_ms,
             .source_end_ms = clip.source_out_ms}};
  }
  std::vector<TimeLine> lines;
  for (std::size_t i = 0; i + 1 < points->size(); ++i) {
    const TimePoint& from = (*points)[i];
    const TimePoint& to = (*points)[i + 1];
    lines.push_back({from.at_ms, to.at_ms, from.source_ms, to.source_ms, is_jump(from)});
  }
  return lines;
}

Direction direction(const Clip& clip) {
  const std::vector<TimeLine> lines = lines_of(clip);
  const auto all = [&](bool (TimeLine::*goes)() const) {
    return std::ranges::all_of(lines,
                               [&](const TimeLine& line) { return !line.jump && (line.*goes)(); });
  };
  if (all(&TimeLine::goes_up)) return Direction::forwards;
  return all(&TimeLine::goes_down) ? Direction::backwards : Direction::mixed;
}

bool is_freeze(const Clip& clip) {
  const std::vector<TimeLine> lines = lines_of(clip);
  return std::ranges::all_of(lines, [&](const TimeLine& line) {
    return line.stands_still() && line.source_ms == lines.front().source_ms;
  });
}

std::string time_kind(const Clip& clip) {
  switch (direction(clip)) {
    case Direction::forwards:
      return "ramp";
    case Direction::backwards:
      return "reversed";
    default:
      return "custom";
  }
}

std::vector<TimeLine> turned_around(const std::vector<TimeLine>& lines) {
  const Ms length = lines.back().end_ms;
  std::vector<TimeLine> result;
  for (auto line = lines.rbegin(); line != lines.rend(); ++line) {
    result.push_back({length - line->end_ms, length - line->at_ms, line->source_end_ms,
                      line->source_ms, line->jump});
  }
  return result;
}

std::pair<std::vector<TimeLine>, std::vector<TimeLine>> split_lines(
    const std::vector<TimeLine>& lines, Ms at_ms) {
  std::pair<std::vector<TimeLine>, std::vector<TimeLine>> parts;
  for (const TimeLine& line : lines) {
    if (line.end_ms <= at_ms) {
      parts.first.push_back(line);
    } else if (line.at_ms >= at_ms) {
      parts.second.push_back(line);
    } else {
      const Ms source = source_on(line, at_ms);
      parts.first.push_back({line.at_ms, at_ms, line.source_ms, source});
      parts.second.push_back({at_ms, line.end_ms, source, line.source_end_ms});
    }
  }
  return parts;
}

void append_lines(std::vector<TimeLine>& lines, const std::vector<TimeLine>& more) {
  if (more.empty()) return;
  const Ms by = (lines.empty() ? 0 : lines.back().end_ms) - more.front().at_ms;
  for (TimeLine line : more) {
    line.at_ms += by;
    line.end_ms += by;
    lines.push_back(line);
  }
}

bool runs_backwards(const Clip& clip) {
  return std::ranges::any_of(lines_of(clip),
                             [](const TimeLine& line) { return !line.jump && line.goes_down(); });
}

void set_lines(Clip& clip, const std::vector<TimeLine>& lines, int speed_before) {
  Points points = points_from(lines);
  const auto [least, most] = std::ranges::minmax(points, {}, &TimePoint::source_ms);
  if (least.source_ms < most.source_ms) {
    clip.source_in_ms = least.source_ms;
    clip.source_out_ms = most.source_ms;
  } else {
    // Only a freeze. At the clip's out point it is the last picture before that.
    const bool at_end = least.source_ms == clip.source_out_ms;
    clip.source_in_ms = least.source_ms - (at_end ? 1 : 0);
    clip.source_out_ms = clip.source_in_ms + 1;
  }
  points = without_needless(points);
  const Ms length = points.back().at_ms;
  const Ms change = points.back().source_ms - points.front().source_ms;
  const std::optional<int> speed =
      points.size() == 2 ? whole_speed(std::abs(change), length, speed_before) : std::nullopt;
  if (speed && change > 0) {
    clip.retime =
        *speed == 100 ? std::nullopt : std::optional(Retime{SpeedPercent(*speed), length, {}});
    return;
  }
  Retime retime{SpeedPercent(speed.value_or(100)), length, {}};
  retime.points = std::optional(std::move(points));
  clip.retime = std::optional(std::move(retime));
}

Ms source_on_lines(const Clip& clip, Ms at_ms) {
  const std::vector<TimeLine> lines = lines_of(clip);
  const Ms at = std::clamp<Ms>(at_ms, 0, duration_ms(clip));
  const auto line = std::ranges::find_if(lines, [&](const TimeLine& l) { return at < l.end_ms; });
  return line == lines.end() ? lines.back().source_end_ms : source_on(*line, at);
}

Ms first_time_of(const Clip& clip, Ms s) {
  const std::vector<TimeLine> lines = lines_of(clip);
  for (const TimeLine& line : lines) {
    if (line.jump || s < std::min(line.source_ms, line.source_end_ms) ||
        s > std::max(line.source_ms, line.source_end_ms)) {
      continue;
    }
    return line.stands_still() ? line.at_ms : time_on(line, s);
  }
  const Ms to_start = std::abs(s - lines.front().source_ms);
  const Ms to_end = std::abs(s - lines.back().source_end_ms);
  return to_start <= to_end ? 0 : duration_ms(clip);
}

Clip piece_of_lines(const Clip& clip, Ms from, Ms to) {
  from -= clip.timeline_start_ms;
  to -= clip.timeline_start_ms;
  std::vector<TimeLine> lines;
  for (const TimeLine& line : lines_of(clip)) {
    const Ms at = std::max(line.at_ms, from);
    const Ms end = std::min(line.end_ms, to);
    if (at >= end) continue;
    lines.push_back({at - from, end - from, source_on(line, at), source_on(line, end), line.jump});
  }
  // A jump at an edge has nothing to jump to. The line next to it takes its millisecond.
  if (lines.size() > 1 && lines.front().jump) {
    lines.erase(lines.begin());
    lines.front().at_ms = 0;
  }
  if (lines.size() > 1 && lines.back().jump) {
    lines.pop_back();
    lines.back().end_ms = to - from;
  }
  Clip result = clip;
  result.timeline_start_ms = clip.timeline_start_ms + from;
  set_lines(result, lines, speed_percent(clip));
  return result;
}

std::optional<std::pair<Ms, Ms>> timeline_range(const Clip& clip, Ms from, Ms to) {
  if (!has_time_map(clip)) {
    from = std::max(from, clip.source_in_ms);
    to = std::min(to, clip.source_out_ms);
    if (from >= to) return std::nullopt;
    return std::pair(timeline_at(clip, from), timeline_at(clip, to));
  }
  /// The part of a line that is in the range.
  const auto part = [&](const TimeLine& line) -> std::optional<std::pair<Ms, Ms>> {
    if (line.jump) return std::nullopt;
    if (line.stands_still()) {
      const Ms s = line.source_ms;
      const bool inside = s >= from && (s < to || (s == to && to == clip.source_out_ms));
      return inside ? std::optional(std::pair(line.at_ms, line.end_ms)) : std::nullopt;
    }
    const Ms low = std::max(from, std::min(line.source_ms, line.source_end_ms));
    const Ms high = std::min(to, std::max(line.source_ms, line.source_end_ms));
    if (low >= high) return std::nullopt;
    return std::pair(time_on(line, line.goes_up() ? low : high),
                     time_on(line, line.goes_up() ? high : low));
  };
  std::optional<std::pair<Ms, Ms>> found;
  for (const TimeLine& line : lines_of(clip)) {
    const auto seen = part(line);
    if (!found) {
      found = seen;
    } else if (seen && seen->first == line.at_ms) {
      found->second = seen->second;
    } else {
      break;
    }
    if (found && found->second != line.end_ms) break;
  }
  if (found) {
    found->first += clip.timeline_start_ms;
    found->second += clip.timeline_start_ms;
  }
  return found;
}

std::optional<Ms> next_jump(const Clip& clip, Ms at_ms) {
  for (const TimeLine& line : lines_of(clip)) {
    if (line.jump && line.at_ms > at_ms) return line.at_ms;
  }
  return std::nullopt;
}

bool is_line_heard(const Clip& clip, const TimeLine& line) {
  if (line.jump || line.stands_still()) return false;
  if (const int speed = speed_percent(clip); speed != 100) return speed >= 25 && speed <= 400;
  // Both lengths are rounded to ms.
  const Ms source = std::abs(line.source_end_ms - line.source_ms);
  const Ms length = line.length();
  return source - 1 <= 4 * (length + 1) && 4 * (source + 1) >= length - 1;
}

bool words_are_heard(const Clip& clip) {
  if (!has_time_map(clip)) return is_speed_heard(clip);
  bool any = false;
  for (const TimeLine& line : lines_of(clip)) {
    if (line.stands_still()) continue;
    if (line.goes_down() || !is_line_heard(clip, line)) return false;
    any = true;
  }
  return any;
}

std::optional<int> constant_speed(const Clip& clip) {
  if (!has_time_map(clip)) return speed_percent(clip);
  const std::vector<TimeLine> lines = lines_of(clip);
  if (lines.size() > 1 || !lines.front().goes_up()) return std::nullopt;
  return line_speed(lines.front());
}

int line_speed(const TimeLine& line) {
  const Ms source = line.source_end_ms - line.source_ms;
  const auto speed = static_cast<int>(divide(std::abs(source) * 100, line.length()));
  return source < 0 ? -speed : speed;
}

int fastest_speed(const Clip& clip) {
  int speed = 1;
  for (const TimeLine& line : lines_of(clip)) {
    if (!line.jump) speed = std::max(speed, std::abs(line_speed(line)));
  }
  return speed;
}

}  // namespace editor
