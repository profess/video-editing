// Values that change while a clip, text or shape plays. Keyframes of clips are at times of the
// source, so they stay on the content when it is trimmed, split or moved; those of texts and shapes
// count from the item's start.
#pragma once

#include <optional>
#include <string>
#include <vector>

#include "document/timeline.hpp"

namespace editor {

using Animations = std::vector<Animation>;

/// Null if the property isn't animated.
const std::vector<Keyframe>* keyframes_of(const Clip& clip, const std::string& property);
const std::vector<Keyframe>* keyframes_of(const TextItem& item, const std::string& property);
const std::vector<Keyframe>* keyframes_of(const ShapeItem& item, const std::string& property);

/// How much of the way is done after the part `t` of the time, from 0 to 1. `easing` as in
/// `Easing`.
double eased(const std::string& easing, double t);
/// Before the first keyframe and after the last one: their value.
double value_at(const std::vector<Keyframe>& keyframes, double at_ms);
/// The animated value, or `constant`.
double value_at(const Clip& clip, const std::string& property, double source_ms, int constant);

struct Limits {
  int least = 0;
  int most = 0;
};
/// The same as those of the constant fields.
Limits limits_of(ItemKind kind, const std::string& property);
/// Whether an item of this kind on this track can have the animation.
bool can_animate(const Track& track, ItemKind kind, const std::string& property);

/// The keyframes of a clip that runs backwards, in order of time if they were in that of the
/// source, and the other way round. Each curve stays with its stretch between two keyframes,
/// mirrored; the last one means nothing and is linear. `hold` isn't mirrored: played backwards it
/// jumps at once.
std::vector<Keyframe> in_other_order(const std::vector<Keyframe>& keyframes);

/// Replaces the animation of a property. Without keyframes it is removed.
void set_keyframes(AnimationsField& field, const std::string& property,
                   std::vector<Keyframe> keyframes);

}  // namespace editor
