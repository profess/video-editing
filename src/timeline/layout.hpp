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

/// An item under the pointer, and what dragging it there would do.
struct Hit {
  std::string id;
  ItemKind kind = ItemKind::clip;
  DragKind drag = DragKind::move;
};
/// All items under the pointer, the one that a click means first. A text wins over the shapes of
/// its track, a short shape over a longer one, and of two as long the one that is drawn on top.
std::vector<Hit> hits_at(const ProjectDocument& document, double x, double y, double px_per_second);
std::optional<Hit> hit_test(const ProjectDocument& document, double x, double y,
                            double px_per_second);

/// The shapes of a track from back to front, as `hits_at` ranks them.
std::vector<const ShapeItem*> shapes_back_to_front(const Track& track);

}  // namespace editor
