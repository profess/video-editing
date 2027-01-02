#include "engine/video/made_picture.hpp"

#include <algorithm>
#include <cmath>
#include <string_view>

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

namespace {
constexpr std::string_view kOutlineEnding = ":person";
}  // namespace

bool shows_person(const VideoLayer& layer) {
  return (layer.mask && layer.mask->person) ||
         std::ranges::any_of(layer.effects, [](const LayerEffect& effect) {
           return effect.mask && effect.mask->person;
         });
}

std::string outline_key(const std::string& decoder) {
  return decoder + std::string(kOutlineEnding);
}

std::string picture_key(const std::string& key) {
  return key.ends_with(kOutlineEnding) ? key.substr(0, key.size() - kOutlineEnding.size()) : key;
}

std::int64_t outline_time_us(std::int64_t us, const MadeFile* picture, const MadeFile& outline) {
  const Ms starts_at = picture ? picture->starts_at_ms : 0;
  return std::max<std::int64_t>(us + (starts_at - outline.starts_at_ms) * 1000, 0);
}

}  // namespace editor
