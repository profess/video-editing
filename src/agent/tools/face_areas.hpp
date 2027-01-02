// The areas of a mask that cover faces while they move (plan 28 §4.4). Only arithmetic on source
// times: no document, no tool.
#pragma once

#include <cstddef>
#include <functional>
#include <optional>
#include <vector>

#include "document/document.hpp"
#include "document/rate.hpp"
#include "footage/footage.hpp"

namespace editor {

/// Looked this far around what a clip shows, so that it can be trimmed.
inline constexpr Ms kSearchedAround = 30'000;
/// A face is covered this long before it was first found, and after it was last found.
inline constexpr Ms kAroundFace = 200;

/// What has to be known about the file and the clip.
struct PictureTimes {
  /// The file's pictures, which say when a cut is seen.
  Rate rate;
  Ms duration_ms = 0;
  /// How much of the file passes during a frame of the project: a clip's first and last frame can
  /// lie this far outside its range.
  Ms frame_ms = 0;
};

/// The number of the first picture after a cut.
std::int64_t picture_of_cut(Ms cut, const Rate& rate);

/// From when until when a face may be seen: from a little before it was found to a little after,
/// but not beyond the cuts around it. `cuts` are in order.
struct Seen {
  Ms from_ms = 0;
  Ms to_ms = 0;
};
Seen seen(const Face& face, const std::vector<Ms>& cuts, Ms duration_ms);

struct FaceAreas {
  std::vector<MaskArea> areas;
  SearchedRange searched;
  /// Faces for which there was no area, because eight larger ones are there at the same time.
  std::vector<int> left_out;
};

/// Ellipses that cover `faces` from the time `shown.from_ms` to `shown.to_ms` and up to 30 s
/// around it, less if that gives too many places. Nothing if even `shown` alone does.
std::optional<FaceAreas> cover_faces(const std::vector<const Face*>& faces,
                                     const std::vector<Ms>& cuts, Seen shown,
                                     const PictureTimes& file);

/// Which of `size` points in order of time are needed, if the others lie nearly on the straight
/// line between two of these. `distance(i, a, b)` is how far point i is off the line from a to b;
/// more than 1 is too far. The first and the last one are always needed.
std::vector<std::size_t> needed(
    std::size_t size, const std::function<double(std::size_t, std::size_t, std::size_t)>& distance);

/// Without the boxes that a straight line between the others meets nearly.
std::vector<FaceBox> fewer(const std::vector<FaceBox>& boxes);

}  // namespace editor
