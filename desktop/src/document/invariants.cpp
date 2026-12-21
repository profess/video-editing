#include "document/invariants.hpp"

#include <algorithm>
#include <string>
#include <unordered_set>

namespace editor {
namespace {

using Ids = std::unordered_set<std::string>;

void require(bool condition, const std::string& message) {
  if (!condition) throw InvariantViolation(message);
}

/// Video and audio tracks: the same rules, plus the asset must have what the track plays.
void check_clips(const Track& track, Ms min_ms, Ids& ids, const std::vector<AssetInfo>& assets) {
  Ms previous_end = 0;
  Ms previous_start = -1;
  for (const Clip& clip : *clips_of(track)) {
    require(ids.insert(clip.id).second, "duplicate id " + clip.id);
    require(clip.timeline_start_ms >= 0 && clip.source_in_ms >= 0,
            "clip " + clip.id + " has a negative time");
    require(duration_ms(clip) >= min_ms, "clip " + clip.id + " is shorter than one frame");
    require(clip.timeline_start_ms >= previous_start,
            "clips on track " + track_id(track) + " are not sorted by start");
    require(clip.timeline_start_ms >= previous_end,
            "clip " + clip.id + " overlaps the previous clip");
    const AssetInfo* asset = find_asset(assets, clip.asset_id);
    require(asset != nullptr, "clip " + clip.id + " references unknown asset " + clip.asset_id);
    require(clip.source_out_ms <= asset->duration_ms,
            "clip " + clip.id + " source range exceeds asset duration");
    if (is_audio(track)) {
      require(asset->has_audio, "clip " + clip.id + " on an audio track has no audio");
    } else {
      require(asset->has_video, "clip " + clip.id + " on a video track has no video");
    }
    previous_start = clip.timeline_start_ms;
    previous_end = end_ms(clip);
  }
}

void check_items(const Track& track, Ms min_ms, Ids& ids) {
  Ms previous_start = -1;
  for (const TextItem& item : *items_of(track)) {
    require(ids.insert(item.id).second, "duplicate id " + item.id);
    require(item.timeline_start_ms >= 0, "text " + item.id + " has a negative time");
    require(item.duration_ms >= min_ms, "text " + item.id + " is shorter than one frame");
    require(item.timeline_start_ms >= previous_start,
            "items on track " + track_id(track) + " are not sorted by start");
    previous_start = item.timeline_start_ms;
  }
}

}  // namespace

void validate_document(const ProjectDocument& document, const std::vector<AssetInfo>& assets) {
  require(std::any_of(document.tracks.begin(), document.tracks.end(), is_video),
          "expected at least one video track");
  Ids ids;
  for (const Track& track : document.tracks) {
    require(ids.insert(track_id(track)).second, "duplicate track id " + track_id(track));
  }
  const Ms min_ms = min_duration_ms(document);
  for (const Track& track : document.tracks) {
    if (is_overlay(track)) {
      check_items(track, min_ms, ids);
    } else {
      check_clips(track, min_ms, ids, assets);
    }
  }
}

}  // namespace editor
