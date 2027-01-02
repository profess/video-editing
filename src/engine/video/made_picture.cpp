#include "engine/video/made_picture.hpp"

#include <algorithm>
#include <cmath>

#include "document/processing.hpp"
#include "engine/video/frame_times.hpp"

namespace editor {

const MadeFile* made_picture(const MadeByClip& made, const std::string& clip_id) {
  const auto found = made.find(clip_id);
  return found != made.end() && found->second.picture ? &*found->second.picture : nullptr;
}

std::set<std::string> smooth_clips(const ProjectDocument& document) {
  std::set<std::string> ids;
  for (const Track& track : document.tracks) {
    const std::vector<Clip>* clips = clips_of(track);
    if (!clips) continue;
    for (const Clip& clip : *clips) {
      if (has_smooth_motion(clip)) ids.insert(clip.id);
    }
  }
  return ids;
}

std::int64_t picture_time_us(std::int64_t source_frame, double source_ms, Rate rate,
                             const MadeFile* made, bool smooth) {
  if (!made) return frame_time_us(source_frame, rate);
  const std::int64_t us =
      smooth ? std::llround(source_ms * 1000) : frame_time_us(source_frame, rate);
  return std::max<std::int64_t>(us - made->starts_at_ms * 1000, 0);
}

std::int64_t picture_time_us(const VideoLayer& layer, Rate rate, const MadeFile* made,
                             bool smooth) {
  const double picture_ms = layer.backwards ? 1000.0 * rate.den / rate.num : 0;
  return picture_time_us(layer.source_frame, layer.source_ms - picture_ms, rate, made, smooth);
}

}  // namespace editor
