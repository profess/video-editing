// Clips whose speed changes, or whose time doesn't run forwards: lines between the points of
// `Retime`. Only this file and `properties.hpp` read the points (plan 27 §4.5).
#pragma once

#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "document/timeline.hpp"

namespace editor {

inline constexpr std::size_t kMaxTimePoints = 400;

/// Times of the clip count from its start.
struct TimeLine {
  Ms at_ms = 0;
  Ms end_ms = 0;
  Ms source_ms = 0;
  Ms source_end_ms = 0;
  /// Back to where a loop starts again. Its millisecond shows nothing of its own.
  bool jump = false;

  Ms length() const { return end_ms - at_ms; }
  bool goes_up() const { return source_end_ms > source_ms; }
  bool goes_down() const { return source_end_ms < source_ms; }
  bool stands_still() const { return source_end_ms == source_ms; }
};

bool has_time_map(const Clip& clip);
/// Never empty. A clip without points is one line.
std::vector<TimeLine> lines_of(const Clip& clip);

/// `forwards` also without points. `mixed`: freezes, forwards and back, and loops.
enum class Direction { forwards, backwards, mixed };
Direction direction(const Clip& clip);

/// Whether its time runs backwards at least in a part.
bool runs_backwards(const Clip& clip);

/// Whether it shows one picture all the time.
bool is_freeze(const Clip& clip);
/// For the agent: "ramp", "reversed" or "custom".
std::string time_kind(const Clip& clip);

/// Gives the clip these lines, and its length and source range from them. `speed_before` is the
/// speed of a clip that is turned around or cut; 100 if it doesn't matter. What one constant speed
/// forwards says just as well is stored like that.
void set_lines(Clip& clip, const std::vector<TimeLine>& lines, int speed_before = 100);
/// The same lines backwards.
std::vector<TimeLine> turned_around(const std::vector<TimeLine>& lines);
/// Both parts of a clip's lines, before and from `at_ms` on.
std::pair<std::vector<TimeLine>, std::vector<TimeLine>> split_lines(
    const std::vector<TimeLine>& lines, Ms at_ms);
/// Appends lines after the last one, each later by the same time.
void append_lines(std::vector<TimeLine>& lines, const std::vector<TimeLine>& more);

/// The source time at `at_ms` after the clip's start, limited to the clip. Needs points.
Ms source_on_lines(const Clip& clip, Ms at_ms);
/// When source time `s` is seen first, counted from the clip's start; if it never is, the nearest
/// edge. Needs points.
Ms first_time_of(const Clip& clip, Ms s);
/// The same as `piece`, which calls it. Needs points.
Clip piece_of_lines(const Clip& clip, Ms from, Ms to);

/// Where a part of the source is seen first, on the timeline; null if the clip doesn't show it.
std::optional<std::pair<Ms, Ms>> timeline_range(const Clip& clip, Ms from, Ms to);

/// The next moment after `at_ms` (from the clip's start) at which a loop starts again; null if
/// there is none.
std::optional<Ms> next_jump(const Clip& clip, Ms at_ms);

/// Whether a line of a clip with points makes sound: from 25 to 400 %, backwards too.
bool is_line_heard(const Clip& clip, const TimeLine& line);
/// Whether what is said can be understood and belongs on the timeline.
bool words_are_heard(const Clip& clip);

/// The speed of a clip that is one line forwards, rounded if it was fitted to a length; null for
/// every other.
std::optional<int> constant_speed(const Clip& clip);
/// The line's speed in percent, rounded: below 0 backwards, 0 for a freeze.
int line_speed(const TimeLine& line);
/// The speed of the clip's fastest part in percent, backwards too; at least 1.
int fastest_speed(const Clip& clip);

}  // namespace editor
