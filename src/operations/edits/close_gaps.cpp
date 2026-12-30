#include <limits>
#include <ranges>
#include <utility>

#include "operations/specs.hpp"
#include "operations/support/common.hpp"
#include "operations/support/make_spec.hpp"

namespace editor {
namespace {

using rfl::Description;

struct CloseGapsParams {
  Description<"Video or audio track. Omit for the main track.", std::optional<std::string>>
      track_id;
  Description<"Only gaps from this time (ms) on.", std::optional<Ms>> start_ms;
  Description<"Only gaps up to this time (ms).", std::optional<Ms>> end_ms;

  void check(const std::string& op) const {
    if (!start_ms.value() || !end_ms.value() || *start_ms.value() < *end_ms.value()) return;
    throw OperationError(op, "params_invalid", "end_ms must be greater than start_ms", "end_ms");
  }
};

CreatedIds close_gaps(ProjectDocument& document, const CloseGapsParams& p, const EditContext&) {
  const std::string op = "close_gaps";
  const Track& track = clip_track_for(document, op, p.track_id.value());
  check_unlocked(op, track);
  const Ms from = p.start_ms.value().value_or(0);
  const Ms to = p.end_ms.value().value_or(std::numeric_limits<Ms>::max());
  std::vector<std::pair<Ms, Ms>> gaps;
  Ms covered = 0;
  for (const Clip& clip : *clips_of(track)) {
    const Ms start = clip.timeline_start_ms;
    if (start > covered && covered >= from && start <= to) gaps.emplace_back(covered, start);
    covered = end_ms(clip);
  }
  if (gaps.empty()) {
    throw OperationError(op, "nothing_to_change", "there is no gap on this track in this range");
  }
  // The last one first, so that the times of the others stay right.
  for (const auto& [start, end] : std::views::reverse(gaps)) {
    ripple(document, op, {track_id(track)}, end, start - end);
  }
  return {};
}

}  // namespace

OperationSpec close_gaps_spec() {
  return edit_spec<CloseGapsParams>(
      "close_gaps",
      "Close the empty stretches between the clips of a track, also the one before its first clip. "
      "What comes later moves left, also on sync-locked tracks.",
      close_gaps);
}

}  // namespace editor
