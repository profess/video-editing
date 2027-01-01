#include "timeline/layout.hpp"

#include <algorithm>
#include <functional>
#include <utility>

namespace editor {
namespace {

/// This close to a clip's edge the pointer trims.
constexpr double kEdgePx = 6;

}  // namespace

std::vector<const Track*> displayed_tracks(const ProjectDocument& document) {
  std::vector<const Track*> tracks;
  for (auto track = document.tracks.rbegin(); track != document.tracks.rend(); ++track) {
    if (!is_audio(*track)) tracks.push_back(&*track);
  }
  for (const Track& track : document.tracks) {
    if (is_audio(track)) tracks.push_back(&track);
  }
  // A track that only the drag in progress would add: rows must not jump under the pointer.
  std::erase_if(tracks,
                [](const Track* track) { return track_id(*track).starts_with(kPreviewId); });
  return tracks;
}

Destination destination_at(const ProjectDocument& document, double y) {
  if (y < 0) return {};
  if (y < kZoneHeight) return OnNewTrack{"video"};
  const std::vector<const Track*> rows = displayed_tracks(document);
  const auto row = static_cast<std::size_t>((y - kZoneHeight) / kRowHeight);
  if (row < rows.size()) return OnTrack{track_id(*rows[row])};
  const double end = kZoneHeight + static_cast<double>(rows.size()) * kRowHeight;
  if (y < end + kZoneHeight) return OnNewTrack{"audio"};
  return {};
}

std::vector<const ShapeItem*> shapes_back_to_front(const Track& track) {
  std::vector<const ShapeItem*> shapes;
  for (const ShapeItem& shape : shapes_of(track)) shapes.push_back(&shape);
  std::ranges::stable_sort(shapes, std::ranges::greater(),
                           [](const ShapeItem* shape) { return shape->duration_ms; });
  return shapes;
}

std::vector<Hit> hits_at(const ProjectDocument& document, double x, double y,
                         double px_per_second) {
  const Destination place = destination_at(document, y);
  const auto* on = std::get_if<OnTrack>(&place);
  if (!on) return {};
  const Track* track = find_track(document, on->id);
  struct Found {
    Hit hit;
    double inside = 0;
  };
  std::vector<Found> found;
  const auto look = [&](const auto& item, ItemKind kind) {
    const double left = to_px(item.timeline_start_ms, px_per_second);
    const double right = std::max(to_px(end_ms(item), px_per_second), left + 2);
    if (x < left || x > right) return;
    // Short clips keep a middle to grab.
    const double edge = std::min(kEdgePx, (right - left) / 4);
    DragKind drag = DragKind::move;
    if (x - left < edge) drag = DragKind::trim_start;
    if (right - x < edge) drag = DragKind::trim_end;
    found.push_back({{.id = item.id, .kind = kind, .drag = drag}, std::min(x - left, right - x)});
  };
  if (const std::vector<Clip>* clips = clips_of(*track)) {
    for (const Clip& clip : *clips) look(clip, ItemKind::clip);
  } else {
    for (const TextItem& item : *items_of(*track)) look(item, ItemKind::text);
  }
  // Where two clips touch, the one more under the pointer.
  std::ranges::stable_sort(found, std::ranges::greater(), &Found::inside);
  const std::vector<const ShapeItem*> shapes = shapes_back_to_front(*track);
  for (auto shape = shapes.rbegin(); shape != shapes.rend(); ++shape) {
    look(**shape, ItemKind::shape);
  }
  std::vector<Hit> hits;
  hits.reserve(found.size());
  for (Found& item : found) hits.push_back(std::move(item.hit));
  return hits;
}

std::optional<Hit> hit_test(const ProjectDocument& document, double x, double y,
                            double px_per_second) {
  std::vector<Hit> hits = hits_at(document, x, y, px_per_second);
  return hits.empty() ? std::nullopt : std::optional(std::move(hits.front()));
}

}  // namespace editor
