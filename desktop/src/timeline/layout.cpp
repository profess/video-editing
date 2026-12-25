#include "timeline/layout.hpp"

#include <algorithm>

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

std::optional<Hit> hit_test(const ProjectDocument& document, double x, double y,
                            double px_per_second) {
  const Destination place = destination_at(document, y);
  const auto* on = std::get_if<OnTrack>(&place);
  if (!on) return std::nullopt;
  const Track* track = find_track(document, on->id);
  std::optional<Hit> found;
  double nearest = 0;
  const auto look = [&](const std::string& id, Ms start, Ms end, bool is_text) {
    const double left = to_px(start, px_per_second);
    const double right = std::max(to_px(end, px_per_second), left + 2);
    if (x < left || x > right) return;
    // Short clips keep a middle to grab.
    const double edge = std::min(kEdgePx, (right - left) / 4);
    const double inside = std::min(x - left, right - x);
    if (found && inside <= nearest)
      return;  // where two clips touch, the one more under the pointer
    nearest = inside;
    DragKind kind = DragKind::move;
    if (x - left < edge) kind = DragKind::trim_start;
    if (right - x < edge) kind = DragKind::trim_end;
    found = Hit{.id = id, .is_text = is_text, .kind = kind};
  };
  if (const std::vector<Clip>* clips = clips_of(*track)) {
    for (const Clip& clip : *clips) look(clip.id, clip.timeline_start_ms, end_ms(clip), false);
  } else {
    for (const TextItem& item : *items_of(*track)) {
      look(item.id, item.timeline_start_ms, end_ms(item), true);
    }
  }
  return found;
}

}  // namespace editor
