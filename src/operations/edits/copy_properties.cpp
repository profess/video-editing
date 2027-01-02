// Gives clips the look, sound or animation of another one (plan 22 §4.2).
#include <algorithm>

#include "document/animation.hpp"
#include "document/effects.hpp"
#include "document/masks.hpp"
#include "document/processing.hpp"
#include "document/properties.hpp"
#include "document/time_map.hpp"
#include "operations/specs.hpp"
#include "operations/support/common.hpp"
#include "operations/support/make_spec.hpp"
#include "operations/support/person_mask.hpp"
#include "operations/support/processing_common.hpp"
#include "operations/support/steady.hpp"

namespace editor {
namespace {

using rfl::Description;

constexpr const char* kOp = "copy_properties";

struct CopyPropertiesParams {
  Description<"Id of the clip whose properties are copied.", std::string> from_clip_id;
  using Ids = rfl::Validator<std::vector<std::string>,
                             rfl::Size<rfl::AllOf<rfl::Minimum<1>, rfl::Maximum<500>>>>;
  Description<"Ids of the clips that get them.", Ids> clip_ids = Ids(std::vector<std::string>(1));
  using Part = rfl::Literal<"place", "look", "effects", "sound", "animation">;
  using Parts =
      rfl::Validator<std::vector<Part>, rfl::Size<rfl::AllOf<rfl::Minimum<1>, rfl::Maximum<5>>>>;
  Description<
      "What to copy, each as a whole: what the first clip doesn't have, the others lose. place: "
      "opacity, size, position, rotation, fit, flips, and the mask that cuts out the clip. look: "
      "colours, shake, processing of the picture. effects: of the picture, with their masks and "
      "keyframes. sound: volume, mute, fades, pan, channels, sound effects, isolated voice. "
      "animation: all other keyframes.",
      Parts>
      parts = Parts(std::vector<Part>(1));
};

/// From the source times of one clip to those of another. Keyframes begin where the clip begins:
/// backwards that is its out point.
Ms shift_between(const Clip& from, const Clip& to) {
  return direction(from) == Direction::backwards ? to.source_out_ms - from.source_out_ms
                                                 : to.source_in_ms - from.source_in_ms;
}

void copy_animation(const Clip& from, Clip& to) {
  std::optional<Animations> animations = from.animations.value();
  if (animations) {
    for (Animation& animation : *animations) {
      clip_property(animation.property.name()).clear_constant(to);
      for (Keyframe& keyframe : animation.keyframes) {
        keyframe.at_ms += shift_between(from, to);
      }
    }
  }
  to.animations = std::move(animations);
}

void copy_part(const std::string& part, const Clip& from, Clip& to) {
  for (const ClipProperty& property : clip_properties()) {
    // A property that the target animates has no constant value.
    if (property.part == part && !keyframes_of(to, property.name)) property.copy_constant(from, to);
  }
  if (part == "place") {
    to.fit = from.fit;
    to.flip_x = from.flip_x;
    to.flip_y = from.flip_y;
    to.mask = from.mask;
    if (to.asset_id != from.asset_id) forget_clip_mask_times(to, from.source_in_ms);
  } else if (part == "look") {
    to.shake_percent = from.shake_percent;
  } else if (part == "effects") {
    to.effects = from.effects;
    shift_amount_keyframes(to, shift_between(from, to));
    if (to.asset_id != from.asset_id) forget_effect_mask_times(to, from.source_in_ms);
  } else if (part == "sound") {
    to.muted = from.muted;
    to.fade_in_ms = from.fade_in_ms;
    to.fade_out_ms = from.fade_out_ms;
    to.pan_percent = from.pan_percent;
    to.channels = from.channels;
    to.sound_effects = from.sound_effects;  // also without sound: then they do nothing
  }
}

/// The processing of the picture goes with the look, that of the voice with the sound. What doesn't
/// fit a clip isn't copied to it.
void copy_processing(const std::vector<std::string>& parts, const Clip& from, const Target& target,
                     const EditContext& context) {
  const auto copies = [&](const char* part) {
    return std::ranges::find(parts, part) != parts.end();
  };
  const AssetInfo* asset = find_asset(context.assets, target.clip->asset_id);
  if (!asset || (!copies("look") && !copies("sound"))) return;
  const Processing had = target.clip->processing.value().value_or(Processing());
  const Processing given = from.processing.value().value_or(Processing());
  Processing wanted = copies("look") ? given : had;
  wanted.isolate_voice_percent = (copies("sound") ? given : had).isolate_voice_percent;
  set_processing(*target.clip, fitting_processing(std::move(wanted), had, *target.track, *asset,
                                                  context.can_smooth_motion));
}

/// Clips on audio tracks have only sound, and only their volume can be animated.
void check_kind(const Track& track, const std::string& clip_id, const Clip& from,
                const std::vector<std::string>& parts) {
  if (!is_audio(track)) return;
  for (std::size_t i = 0; i < parts.size(); ++i) {
    const auto& animations = from.animations.value();
    const bool possible =
        parts[i] == "sound" ||
        (parts[i] == "animation" &&
         (!animations || std::ranges::all_of(*animations, [&](const Animation& animation) {
           return can_animate(track, ItemKind::clip, animation.property.name());
         })));
    if (possible) continue;
    throw OperationError(kOp, "property_not_applicable",
                         "clip " + clip_id +
                             " is on an audio track, so only its sound and the "
                             "animation of its volume can be copied; not " +
                             parts[i],
                         "parts." + std::to_string(i));
  }
}

CreatedIds copy_properties(ProjectDocument& document, const CopyPropertiesParams& p,
                           const EditContext& context) {
  std::vector<std::string> parts;
  for (const auto& part : raw(p.parts)) parts.push_back(part.name());
  const Clip* found = nullptr;
  for (const Track& track : document.tracks) {
    const std::vector<Clip>* clips = clips_of(track);
    if (!clips) continue;
    const auto clip = std::ranges::find(*clips, p.from_clip_id.value(), &Clip::id);
    if (clip == clips->end()) continue;
    found = &*clip;
    check_kind(track, clip->id, *clip, parts);
  }
  if (!found) {
    throw OperationError(kOp, "clip_not_found", "no clip with id " + p.from_clip_id.value(),
                         "from_clip_id");
  }
  const Clip from = *found;
  const std::vector<Target> targets = find_clips(document, kOp, raw(p.clip_ids));
  for (const Target& target : targets) check_kind(*target.track, target.clip->id, from, parts);
  const auto copies = [&](const char* part) {
    return std::ranges::find(parts, part) != parts.end();
  };
  const bool animate = copies("animation");
  const bool moving_effects =
      copies("effects") && std::ranges::any_of(effects_of(from), is_amount_animated);
  if ((animate && from.animations.value()) || moving_effects) {
    for (const Target& target : targets) {
      if (direction(from) != Direction::mixed && direction(from) == direction(*target.clip)) {
        continue;
      }
      throw OperationError(kOp, "keyframes_need_one_direction",
                           "keyframes can only be copied between clips that both run forwards "
                           "or both run backwards, without a freeze or a loop",
                           target.field);
    }
  }
  // First, because it decides which constant values are possible.
  for (const Target& target : targets) {
    if (animate) copy_animation(from, *target.clip);
    for (const std::string& part : parts) copy_part(part, from, *target.clip);
    copy_processing(parts, from, target, context);
    check_person(kOp, "parts", *target.clip, context);
  }
  check_steady(kOp, "parts", targets);
  return {};
}

}  // namespace

OperationSpec copy_properties_spec() {
  return edit_spec<CopyPropertiesParams>(
      kOp,
      "Make clips look or sound like another clip: copies its properties to them. The speed isn't "
      "copied.",
      copy_properties);
}

}  // namespace editor
