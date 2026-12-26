#include "operations/support/placement.hpp"

#include "operations/support/common.hpp"

namespace editor {

Ms make_room(ProjectDocument& document, const std::string& op, const Track& track, Ms drop,
             Ms duration, const Clip* lifted, const std::optional<std::string>& excluded_track) {
  check_not_negative(op, drop, "timeline_start_ms");
  const std::vector<std::string> edited = {track_id(track)};

  std::optional<Ms> insert_at;
  std::optional<Ms> next_start;
  for (const Clip& clip : *clips_of(track)) {
    const Ms start = clip.timeline_start_ms;
    const Ms end = end_ms(clip);
    if (!insert_at && start <= drop && drop < end) {
      insert_at = drop - start <= end - drop ? start : end;
    }
    if (start >= drop && (!next_start || start < *next_start)) next_start = start;
  }

  if (insert_at) {
    Ms at = *insert_at;
    if (lifted) {
      const Ms old_end = end_ms(*lifted);
      ripple(document, op, edited, old_end, -duration_ms(*lifted));
      if (at >= old_end) at -= duration_ms(*lifted);
    }
    ripple(document, op, edited, at, duration, excluded_track);
    return at;
  }
  if (next_start && drop + duration > *next_start) {
    ripple(document, op, edited, *next_start, drop + duration - *next_start, excluded_track);
  }
  return drop;
}

}  // namespace editor
