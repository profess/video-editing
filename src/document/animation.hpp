// Values that change while a clip or text plays. Keyframes of clips are at times of the source, so
// they stay on the content when it is trimmed, split or moved; those of texts count from its start.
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

/// Before the first keyframe and after the last one: their value.
double value_at(const std::vector<Keyframe>& keyframes, double at_ms);
/// The animated value, or `constant`.
double value_at(const Clip& clip, const std::string& property, double source_ms, int constant);

struct Limits {
  int least = 0;
  int most = 0;
};
/// The same as those of the constant fields.
Limits limits_of(const std::string& property);
/// Whether an item on this track can have the animation.
bool can_animate(const Track& track, const std::string& property);

/// Replaces the animation of a property. Without keyframes it is removed.
void set_keyframes(AnimationsField& field, const std::string& property,
                   std::vector<Keyframe> keyframes);

}  // namespace editor
