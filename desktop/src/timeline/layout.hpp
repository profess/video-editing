// Where tracks and clips are in the track area, and what is under the pointer.
//
// Positions are pixels: x from time 0, y from the top of the zone for new video tracks. Below it
// come the rows, then the zone for new audio tracks.
#pragma once

#include <optional>
#include <string>
#include <vector>

#include "timeline/drag.hpp"

namespace editor {

inline constexpr int kRowHeight = 64;
inline constexpr int kZoneHeight = 28;

/// In the order they are shown: video and overlay tracks from top to bottom, then audio. Without
/// tracks that only a preview has.
std::vector<const Track*> displayed_tracks(const ProjectDocument& document);

Destination destination_at(const ProjectDocument& document, double y);

/// A clip or text under the pointer, and what dragging it there would do.
struct Hit {
  std::string id;
  bool is_text = false;
  DragKind kind = DragKind::move;
};
std::optional<Hit> hit_test(const ProjectDocument& document, double x, double y,
                            double px_per_second);

}  // namespace editor
