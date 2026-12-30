#include "operations/support/cut_range.hpp"

#include <utility>

#include "document/properties.hpp"

namespace editor {

void cut_range(const ProjectDocument& document, Track& track, Ms start, Ms end,
               const EditContext& context, CreatedIds& created) {
  const Ms min_ms = min_duration_ms(document);
  std::vector<Clip> kept;
  for (const Clip& clip : *clips_of(track)) {
    const Ms clip_start = clip.timeline_start_ms;
    const Ms clip_end = end_ms(clip);
    if (clip_end <= start || clip_start >= end) {
      kept.push_back(clip);
      continue;
    }
    const bool has_left = start - clip_start >= min_ms;
    if (has_left) kept.push_back(piece(clip, clip_start, start));
    if (clip_end - end < min_ms) continue;
    Clip right = piece(clip, end, clip_end);
    if (has_left) {
      right.id = context.new_id();
      created.push_back(right.id);
      mark_split(kept.back(), right);
    }
    kept.push_back(std::move(right));
  }
  *clips_of(track) = std::move(kept);
}

}  // namespace editor
