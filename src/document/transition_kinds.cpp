#include "document/transition_kinds.hpp"

#include <algorithm>

#include "document/generic.hpp"

namespace editor {

const std::vector<TransitionKind>& transition_kinds() {
  static const std::vector<TransitionKind> kinds = {
      {.type = "dissolve",
       .label = "Dissolve",
       .group = "fade",
       .about = "one picture fades into the other; calm"},
      {.type = "dip_to_black",
       .label = "Dip to black",
       .group = "fade",
       .about = "through black",
       .color = "#000000"},
      {.type = "dip_to_white",
       .label = "Dip to white",
       .group = "fade",
       .about = "slowly through white; for a flash use flash",
       .color = "#FFFFFF"},
      {.type = "dip_to_color",
       .label = "Dip to a colour",
       .group = "fade",
       .about = "through any color",
       .has_color = true,
       .color = "#000000"},
      {.type = "film_dissolve",
       .label = "Film dissolve",
       .group = "fade",
       .about = "a dissolve in which bright parts glow through",
       .code = 13},
      {.type = "flash",
       .label = "Flash",
       .group = "fade",
       .about = "a white flash at the cut",
       .code = 14},
      {.type = "blur_dissolve",
       .label = "Blur dissolve",
       .group = "fade",
       .about = "blurs away and comes back sharp"},
      {.type = "glitch_cut",
       .label = "Glitch",
       .group = "fade",
       .about = "a cut with a broken signal around it"},
      {.type = "crossfade",
       .label = "Crossfade",
       .group = "fade",
       .about = "of the sound; the only one for audio tracks",
       .easing = ""},
      {.type = "wipe",
       .label = "Wipe",
       .group = "wipe",
       .about = "an edge uncovers the new picture",
       .code = 1,
       .angles = Angles::any},
      {.type = "clock_wipe",
       .label = "Clock",
       .group = "wipe",
       .about = "like the hand of a clock",
       .code = 2},
      {.type = "barn_doors",
       .label = "Barn doors",
       .group = "wipe",
       .about = "opens from the middle to two sides",
       .code = 3,
       .angles = Angles::any},
      {.type = "iris",
       .label = "Circle",
       .group = "wipe",
       .about = "a circle that grows from the middle",
       .code = 4},
      {.type = "blinds",
       .label = "Blinds",
       .group = "wipe",
       .about = "ten strips at once",
       .code = 5,
       .angles = Angles::any,
       .angle = 90},
      {.type = "noise_wipe",
       .label = "Cloudy",
       .group = "wipe",
       .about = "in cloudy spots",
       .code = 6},
      {.type = "push",
       .label = "Push",
       .group = "movement",
       .about = "the new picture pushes the old one out",
       .code = 7,
       .angles = Angles::quarter,
       .angle = 180,
       .easing = "ease_in_out"},
      {.type = "slide",
       .label = "Slide over",
       .group = "movement",
       .about = "the new picture slides over the old one",
       .code = 8,
       .angles = Angles::quarter,
       .angle = 180,
       .easing = "ease_out"},
      {.type = "whip",
       .label = "Whip pan",
       .group = "movement",
       .about = "a fast, blurred push; energetic",
       .code = 9,
       .angles = Angles::quarter,
       .angle = 180,
       .easing = "ease_in_out"},
      {.type = "zoom_in",
       .label = "Zoom in",
       .group = "movement",
       .about = "flies into the new picture",
       .code = 10,
       .easing = "ease_in_out"},
      {.type = "zoom_out",
       .label = "Zoom out",
       .group = "movement",
       .about = "flies back out of the old picture",
       .code = 11,
       .easing = "ease_in_out"},
      {.type = "spin",
       .label = "Spin",
       .group = "movement",
       .about = "both pictures turn by a quarter",
       .code = 12,
       .easing = "ease_in_out"},
  };
  return kinds;
}

const TransitionKind& kind_of(const TransitionIn& transition) {
  return *std::ranges::find(transition_kinds(), transition.type.name(), &TransitionKind::type);
}

bool allows_angle(const TransitionKind& kind, int degrees) {
  if (kind.angles == Angles::none) return false;
  if (kind.angles == Angles::quarter) {
    return degrees >= 0 && degrees < 360 && degrees % 90 == 0;
  }
  return degrees >= 0 && degrees <= 360;
}

bool shows_one_clip(const TransitionKind& kind) {
  return !kind.color.empty() || kind.type == "glitch_cut";
}

TransitionValues values_of(const TransitionIn& transition) {
  const TransitionKind& kind = kind_of(transition);
  const auto& angle = transition.angle_degrees.value();
  const auto& color = transition.color.value();
  const auto& easing = transition.easing.value();
  return {.angle = angle ? raw(*angle) : kind.angle,
          .color = color ? raw(*color) : kind.color,
          .easing = easing ? easing->name() : kind.easing};
}

TransitionIn normal(TransitionIn transition) {
  const TransitionKind& kind = kind_of(transition);
  const TransitionValues values = values_of(transition);
  if (values.angle == kind.angle) transition.angle_degrees = TransitionAngle{};
  if (values.color == kind.color) transition.color = TransitionColor{};
  if (values.easing == kind.easing) transition.easing = TransitionEasing{};
  return transition;
}

}  // namespace editor
