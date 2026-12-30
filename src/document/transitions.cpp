#include "document/transitions.hpp"

#include <algorithm>

#include "document/generic.hpp"
#include "document/properties.hpp"

namespace editor {

const Clip* clip_before(const std::vector<Clip>& clips, std::size_t i, Ms min_duration_ms) {
  if (i == 0 || i >= clips.size()) return nullptr;
  const Clip& before = clips[i - 1];
  return clips[i].timeline_start_ms - end_ms(before) <= min_duration_ms ? &before : nullptr;
}

Ms longest_transition(const Clip& before, const Clip& clip) {
  return std::min(duration_ms(before), duration_ms(clip));
}

std::optional<ActiveTransition> active_transition(const std::vector<Clip>& clips, std::size_t i,
                                                  Ms min_duration_ms) {
  if (i >= clips.size()) return std::nullopt;
  const std::optional<TransitionIn>& asked = clips[i].transition_in.value();
  if (!asked) return std::nullopt;
  const Clip* before = clip_before(clips, i, min_duration_ms);
  if (!before || is_disabled(*before) || is_disabled(clips[i])) return std::nullopt;
  const Ms longest = longest_transition(*before, clips[i]);
  const Ms shortest = shortest_transition(min_duration_ms);
  if (longest < shortest) return std::nullopt;
  return ActiveTransition{before, asked->type,
                          std::clamp<Ms>(asked->duration_ms.value(), shortest, longest)};
}

}  // namespace editor
