#include <algorithm>
#include <functional>
#include <tuple>
#include <utility>

#include "analysis/faces.hpp"
#include "document/timeline.hpp"

namespace editor {
namespace {

/// Longer out of sight, and it counts as another face.
constexpr Ms kLongestGap = 1000;
constexpr double kLeastOverlap = 0.3;
/// Seen less often, it is mostly a mistake.
constexpr std::size_t kFewestBoxes = 3;
constexpr Ms kShortStretch = 1000;

/// The common area as a part of the joint one.
double overlap(const FaceBox& a, const FaceBox& b) {
  const auto common = [](int at, int size, int other_at, int other_size) {
    const double from = std::max(at - size / 2.0, other_at - other_size / 2.0);
    const double to = std::min(at + size / 2.0, other_at + other_size / 2.0);
    return std::max(0.0, to - from);
  };
  const double both = common(a.x, a.width, b.x, b.width) * common(a.y, a.height, b.y, b.height);
  const double joint =
      static_cast<double>(a.width) * a.height + static_cast<double>(b.width) * b.height - both;
  return joint > 0 ? both / joint : 0;
}

/// Without the small jumps of a box from picture to picture. Only between neighbours that are
/// equally far: otherwise the mean of a moving face would lie beside it.
std::vector<FaceBox> smoothed(const std::vector<FaceBox>& boxes) {
  std::vector<FaceBox> result = boxes;
  for (std::size_t i = 1; i + 1 < boxes.size(); ++i) {
    const FaceBox& a = boxes[i - 1];
    const FaceBox& b = boxes[i];
    const FaceBox& c = boxes[i + 1];
    if (b.at_ms - a.at_ms != c.at_ms - b.at_ms) continue;
    const auto mean = [](int x, int y, int z) {
      return static_cast<int>(divide(std::int64_t{x} + y + z + 30'000, 3)) - 10'000;
    };
    result[i] = {.at_ms = b.at_ms,
                 .x = mean(a.x, b.x, c.x),
                 .y = mean(a.y, b.y, c.y),
                 .width = mean(a.width, b.width, c.width),
                 .height = mean(a.height, b.height, c.height)};
  }
  return result;
}

/// Gives each new box to the face that it overlaps most; the best pairs first.
void add_picture(const FaceBoxes& boxes, std::vector<Face>& open) {
  std::vector<std::tuple<double, std::size_t, std::size_t>> pairs;  // overlap, face, box
  for (std::size_t face = 0; face < open.size(); ++face) {
    for (std::size_t box = 0; box < boxes.size(); ++box) {
      const double common = overlap(open[face].boxes.back(), boxes[box]);
      if (common >= kLeastOverlap) pairs.emplace_back(common, face, box);
    }
  }
  std::ranges::stable_sort(pairs, std::greater(), [](const auto& pair) { return get<0>(pair); });
  std::vector<bool> face_taken(open.size());
  std::vector<bool> box_taken(boxes.size());
  for (const auto& [common, face, box] : pairs) {
    if (face_taken[face] || box_taken[box]) continue;
    face_taken[face] = box_taken[box] = true;
    open[face].boxes.push_back(boxes[box]);
  }
  for (std::size_t box = 0; box < boxes.size(); ++box) {
    if (!box_taken[box]) open.push_back({.boxes = {boxes[box]}});
  }
}

}  // namespace

std::vector<Face> join_faces(const std::vector<FaceBoxes>& pictures, const std::vector<Ms>& cuts,
                             Ms duration_ms) {
  std::vector<Face> faces;
  std::vector<Face> open;
  auto next_cut = cuts.begin();
  Ms stretch_from = 0;
  const auto close = [&](const auto& ends, bool short_stretch) {
    const auto kept = std::stable_partition(open.begin(), open.end(),
                                            [&](const Face& face) { return !ends(face); });
    for (auto face = kept; face != open.end(); ++face) {
      if (face->boxes.size() < kFewestBoxes && !short_stretch) continue;
      faces.push_back({.boxes = smoothed(face->boxes)});
    }
    open.erase(kept, open.end());
  };
  const auto all = [](const Face&) { return true; };
  for (const FaceBoxes& boxes : pictures) {
    if (boxes.empty()) continue;
    const Ms at = boxes.front().at_ms;
    for (; next_cut != cuts.end() && *next_cut <= at; ++next_cut) {
      close(all, *next_cut - stretch_from < kShortStretch);
      stretch_from = *next_cut;
    }
    const Ms stretch_to = next_cut == cuts.end() ? duration_ms : *next_cut;
    close([&](const Face& face) { return at - face.boxes.back().at_ms > kLongestGap; },
          stretch_to - stretch_from < kShortStretch);
    add_picture(boxes, open);
  }
  close(all, (next_cut == cuts.end() ? duration_ms : *next_cut) - stretch_from < kShortStretch);
  std::ranges::stable_sort(faces, {}, [](const Face& face) {
    return std::pair(face.boxes.front().at_ms, face.boxes.front().x);
  });
  for (std::size_t i = 0; i < faces.size(); ++i) faces[i].id = static_cast<int>(i) + 1;
  return faces;
}

}  // namespace editor
