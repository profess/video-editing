// Questions about a document: finding tracks and items, times, and asset facts.
#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "document/document.hpp"

namespace editor {

/// What operations need to know about an asset. Describes the original file (plans/12 D12).
struct AssetInfo {
  std::string id;
  Ms duration_ms = 0;
  int width = 0;
  int height = 0;
  int fps_num = 0;
  int fps_den = 1;
  bool has_audio = false;
  std::string original_filename;
  bool has_video = true;
};

const AssetInfo* find_asset(const std::vector<AssetInfo>& assets, std::string_view id);

/// a / b for a >= 0 and b > 0; halves go up.
constexpr std::int64_t divide(std::int64_t a, std::int64_t b) { return (2 * a + b) / (2 * b); }

/// How long the clip is on the timeline. Not its source range, if it has a speed.
inline Ms duration_ms(const Clip& clip) {
  const std::optional<Retime>& retime = clip.retime.value();
  return retime ? retime->duration_ms : clip.source_out_ms - clip.source_in_ms;
}
inline Ms end_ms(const Clip& clip) { return clip.timeline_start_ms + duration_ms(clip); }
inline Ms end_ms(const TextItem& item) { return item.timeline_start_ms + item.duration_ms; }

// Fields every kind of track has.
const std::string& track_id(const Track& track);
const std::string& track_name(const Track& track);
std::string track_kind(const Track& track);
bool is_locked(const Track& track);
bool is_sync_locked(const Track& track);
/// False for an overlay track.
bool is_muted(const Track& track);

/// The clips of a video or audio track; null for an overlay track.
std::vector<Clip>* clips_of(Track& track);
const std::vector<Clip>* clips_of(const Track& track);

/// The items of an overlay track; null for a video or audio track.
std::vector<TextItem>* items_of(Track& track);
const std::vector<TextItem>* items_of(const Track& track);

bool is_video(const Track& track);
bool is_audio(const Track& track);
bool is_overlay(const Track& track);
/// The overlay track with the spoken words.
bool is_caption_track(const Track& track);

/// Null if there is no such track.
Track* find_track(ProjectDocument& document, std::string_view id);
const Track* find_track(const ProjectDocument& document, std::string_view id);

/// Null if the project has none.
const Track* caption_track(const ProjectDocument& document);

/// The first video track in list order (the bottom one). Throws std::logic_error if there is
/// none, which no valid document allows.
Track& main_track(ProjectDocument& document);
const Track& main_track(const ProjectDocument& document);

/// One frame at the project rate, rounded up: the shortest allowed clip or text.
Ms min_duration_ms(const ProjectDocument& document);

/// End of the last clip or item on any track; 0 for an empty project.
Ms duration_ms(const ProjectDocument& document);

/// Orders each track's clips and items by start time, then id.
void sort_items(ProjectDocument& document);

/// The number of characters (Unicode code points) in UTF-8 text.
std::size_t character_count(std::string_view text);

}  // namespace editor
