// How clips follow the ones before them.
#include <algorithm>

#include "document/transitions.hpp"
#include "operations/specs.hpp"
#include "operations/support/common.hpp"
#include "operations/support/make_spec.hpp"

namespace editor {
namespace {

using rfl::DefaultVal;
using rfl::Description;

constexpr const char* kOp = "set_transition";

struct SetTransitionParams {
  using Ids = rfl::Validator<std::vector<std::string>,
                             rfl::Size<rfl::AllOf<rfl::Minimum<1>, rfl::Maximum<500>>>>;
  Description<
      "Ids of the clips that come in: for a transition between A and B, the id of B. "
      "Several clips change several cuts at once.",
      Ids>
      clip_ids = Ids(std::vector<std::string>(1));
  using Type = rfl::Literal<"none", "dissolve", "dip_to_black", "dip_to_white", "crossfade">;
  Description<
      "dissolve, dip_to_black and dip_to_white are for video tracks, crossfade (of the "
      "sound) for audio tracks. none removes the transition.",
      Type>
      type;
  using Duration = Description<
      "How long the whole transition is (ms); half of it lies on each "
      "side of the cut.",
      rfl::Validator<Ms, rfl::Minimum<1>>>;
  DefaultVal<Duration> duration_ms = Duration(rfl::Validator<Ms, rfl::Minimum<1>>(500));
};

void remove_transitions(const std::vector<Target>& targets) {
  bool changed = false;
  for (const Target& target : targets) {
    changed = changed || target.clip->transition_in.value().has_value();
    target.clip->transition_in = std::optional<TransitionIn>();
  }
  if (!changed) {
    throw OperationError(kOp, "nothing_to_change", "none of these clips has a transition");
  }
}

void check_kind(const Track& track, const std::string& type) {
  if ((type == "crossfade") == is_audio(track)) return;
  throw OperationError(kOp, "transition_kind_mismatch",
                       is_audio(track) ? type + " is for video tracks; use crossfade"
                                       : "crossfade is for audio tracks; use dissolve",
                       "type");
}

CreatedIds set_transition(ProjectDocument& document, const SetTransitionParams& p,
                          const EditContext&) {
  const std::vector<Target> targets = find_clips(document, kOp, raw(p.clip_ids));
  const std::string type = p.type.value().name();
  if (type == "none") {
    remove_transitions(targets);
    return {};
  }
  const Ms length = raw(p.duration_ms);
  const Ms min_ms = min_duration_ms(document);
  std::optional<Ms> longest;  // that fits all these cuts
  for (const Target& target : targets) {
    check_kind(*target.track, type);
    const std::vector<Clip>& clips = *clips_of(*target.track);
    const Clip* before =
        clip_before(clips, static_cast<std::size_t>(target.clip - clips.data()), min_ms);
    if (!before) {
      throw OperationError(kOp, "no_clip_before",
                           "no clip ends right before clip " + target.clip->id + " starts",
                           target.field);
    }
    const Ms fits = longest_transition(*before, *target.clip);
    longest = std::min(longest.value_or(fits), fits);
  }
  if (length > *longest) {
    throw OperationError(
        kOp, "transition_too_long",
        "a transition can't be longer than the shorter of its two clips: at most " +
            std::to_string(*longest) + " ms here",
        "duration_ms");
  }
  if (length < shortest_transition(min_ms)) {
    throw OperationError(kOp, "transition_too_short",
                         "a transition takes at least two frames: " +
                             std::to_string(shortest_transition(min_ms)) + " ms",
                         "duration_ms");
  }
  for (const Target& target : targets) {
    target.clip->transition_in = std::optional(
        TransitionIn{.type = TransitionType::from_string(type).value(), .duration_ms = length});
  }
  return {};
}

}  // namespace

OperationSpec set_transition_spec() {
  return edit_spec<SetTransitionParams>(
      kOp,
      "Add, change or remove the transition with which clips follow the one right before them on "
      "their track. The clips stay where they are. A crossfade between video clips is a dissolve.",
      set_transition);
}

}  // namespace editor
