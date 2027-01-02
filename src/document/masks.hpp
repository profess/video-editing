// Which part of a picture a mask means, at a time of its source. Nobody else unwraps its fields.
#pragma once

#include <cstddef>
#include <optional>
#include <string>

#include "document/document.hpp"

namespace editor {

inline constexpr std::size_t kMaxAreas = 8;
inline constexpr std::size_t kMaxPlaces = 2000;
/// Limits of a place, in thousandths.
inline constexpr int kLeastPlace = -1000;
inline constexpr int kMostPlace = 2000;
inline constexpr int kMostAreaSize = 3000;

/// An area at a moment, in thousandths of the file's picture, with decimals: a whole thousandth is
/// 3.8 pixels at 4K, and a slow area would move in steps.
struct AreaAt {
  double x = 0;
  double y = 0;
  /// 0 if the area isn't there.
  double width = 0;
  double height = 0;
};
/// Not for a person.
AreaAt area_at(const MaskArea& area, double source_ms);

bool is_person(const MaskArea& area);
/// It means the persons in the picture, so it has no places. Their outline is a file of its own.
bool has_person(const Mask& mask);
/// The clip's own mask, or that of an effect that is switched on.
bool has_person(const Clip& clip);

int corner_percent(const MaskArea& area);
int rotation_degrees(const MaskArea& area);
int feather_percent(const Mask& mask);
bool is_inverted(const Mask& mask);
/// Whether its places were found in the pictures, so that only a part of the file is known.
bool is_searched(const Mask& mask);
bool is_searched(const Effect& effect);
/// False at times for which nobody has looked: then the mask counts as the whole picture.
bool is_known_at(const Mask& mask, double source_ms);
/// Any area has more than one place.
bool is_moving(const Mask& mask);
/// Its places belong to times of the original picture, so stabilising would move them off their
/// subject (plan 29 §4.8a).
bool moves(const Mask& mask);
/// The clip's own mask or that of any effect moves, also of one that is switched off.
bool has_moving_mask(const Clip& clip);
/// The clip shows a part of its file in which nobody has looked for faces, so its whole picture is
/// blurred there. What is switched off doesn't count.
bool shows_unsearched(const Clip& clip);

/// Absent instead of usual values, and the time 0 for single places, so that equal masks have
/// equal JSON.
Mask normal(Mask mask);
bool same_masks(const std::optional<Mask>& a, const std::optional<Mask>& b);

/// What is wrong with it, for the invariants; empty if nothing is. Only an effect may have
/// `searched`.
std::string problem_of(const Mask& mask, bool of_effect);

/// For a clip that now shows another file, in which the times of the places mean nothing: every
/// area keeps the place it had at `source_ms`, and nothing counts as searched.
void forget_times(Mask& mask, Ms source_ms);
/// The same for the mask of a clip, and for those of its effects.
void forget_clip_mask_times(Clip& clip, Ms source_ms);
void forget_effect_mask_times(Clip& clip, Ms source_ms);

}  // namespace editor
