// How clips follow the ones before them.
#include <algorithm>

#include "document/transition_kinds.hpp"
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
  /// `TransitionType` and "none".
  using Type = rfl::Literal<"none", "dissolve", "dip_to_black", "dip_to_white", "crossfade", "wipe",
                            "clock_wipe", "barn_doors", "iris", "blinds", "noise_wipe", "push",
                            "slide", "whip", "zoom_in", "zoom_out", "spin", "dip_to_color",
                            "film_dissolve", "flash", "blur_dissolve", "glitch_cut">;
  Description<
      "crossfade (of the sound) is for audio tracks, all others for video tracks. none removes the "
      "transition.",
      Type>
      type;
  using Duration = Description<
      "How long the whole transition is (ms); half of it lies on each "
      "side of the cut.",
      rfl::Validator<Ms, rfl::Minimum<1>>>;
  DefaultVal<Duration> duration_ms = Duration(rfl::Validator<Ms, rfl::Minimum<1>>(500));
  TransitionAngle angle_degrees;
  TransitionColor color;
  TransitionEasing easing;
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

/// What is asked for, in its normal form.
TransitionIn given(const std::string& type, const SetTransitionParams& p) {
  const TransitionIn result{.type = TransitionType::from_string(type).value(),
                            .duration_ms = raw(p.duration_ms),
                            .angle_degrees = p.angle_degrees,
                            .color = p.color,
                            .easing = p.easing};
  const TransitionKind& kind = kind_of(result);
  const auto refuse = [&](const char* setting) {
    throw OperationError(kOp, "setting_not_available", type + " has no " + setting, setting);
  };
  const auto& angle = p.angle_degrees.value();
  if (angle && kind.angles == Angles::none) refuse("angle_degrees");
  if (p.color.value() && !kind.has_color) refuse("color");
  if (p.easing.value() && kind.easing.empty()) refuse("easing");
  if (angle && !allows_angle(kind, angle->value())) {
    throw OperationError(kOp, "value_out_of_range",
                         "angle_degrees of " + type + " must be 0, 90, 180 or 270",
                         "angle_degrees");
  }
  return normal(result);
}

CreatedIds set_transition(ProjectDocument& document, const SetTransitionParams& p,
                          const EditContext&) {
  const std::vector<Target> targets = find_clips(document, kOp, raw(p.clip_ids));
  const std::string type = p.type.value().name();
  if (type == "none") {
    remove_transitions(targets);
    return {};
  }
  const TransitionIn transition = given(type, p);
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
    target.clip->transition_in = std::optional(transition);
  }
  return {};
}

/// Made from the table, so that it can't get out of date.
std::string description() {
  std::string text =
      "Add, change or remove the transition with which clips follow the one right before them on "
      "their track. The clips stay where they are. A crossfade between video clips is a dissolve. "
      "Settings that are left out get the usual value, in brackets below. quarter: only 0, 90, 180 "
      "or 270. easing is linear unless it says otherwise.\n";
  for (const TransitionKind& kind : transition_kinds()) {
    text += kind.type + ": " + kind.about + ".";
    if (kind.angles != Angles::none) {
      text += std::string(" angle_degrees") + (kind.angles == Angles::quarter ? " quarter" : "") +
              " (" + std::to_string(kind.angle) + ")";
    }
    if (kind.has_color) text += " color (" + kind.color + ")";
    if (!kind.easing.empty() && kind.easing != "linear") text += " easing (" + kind.easing + ")";
    text += "\n";
  }
  text.pop_back();
  return text;
}

}  // namespace

OperationSpec set_transition_spec() {
  return edit_spec<SetTransitionParams>(kOp, description(), set_transition);
}

}  // namespace editor
