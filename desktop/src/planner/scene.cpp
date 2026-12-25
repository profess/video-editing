#include "planner/scene.hpp"

#include <algorithm>

#include "operations/support/params.hpp"

namespace editor {

int fps_of(const ProjectDocument& document) { return raw(document.settings.fps); }

std::int64_t frame_count(const ProjectDocument& document) {
  return project_frame(duration_ms(document), fps_of(document));
}

Rect contain_rect(int width, int height, int canvas_width, int canvas_height) {
  const std::int64_t w = width;
  const std::int64_t h = height;
  Rect rect;
  if (w * canvas_height > canvas_width * h) {
    rect.width = canvas_width;
    rect.height = static_cast<int>(divide(h * canvas_width, w));
  } else {
    rect.height = canvas_height;
    rect.width = static_cast<int>(divide(w * canvas_height, h));
  }
  rect.x = (canvas_width - rect.width) / 2;
  rect.y = (canvas_height - rect.height) / 2;
  return rect;
}

Facts facts_of(const std::vector<AssetInfo>& assets) {
  Facts facts;
  for (const AssetInfo& asset : assets) {
    SourceFacts source{.rate = {asset.fps_num, asset.fps_den},
                       .width = asset.width,
                       .height = asset.height,
                       .has_video = asset.has_video,
                       .has_audio = asset.has_audio};
    if (asset.has_video) {
      source.frame_count = std::max<std::int64_t>(
          1, divide(asset.duration_ms * asset.fps_num, std::int64_t{1000} * asset.fps_den));
    }
    facts[asset.id] = source;
  }
  return facts;
}

std::int64_t source_frame(const Clip& clip, std::int64_t frame, int fps, const SourceFacts& facts) {
  const std::int64_t first = project_frame(clip.timeline_start_ms, fps);
  const std::int64_t index = divide(
      (clip.source_in_ms * fps + std::max<std::int64_t>(frame - first, 0) * 1000) * facts.rate.num,
      std::int64_t{1000} * fps * facts.rate.den);
  return std::clamp<std::int64_t>(index, 0, facts.frame_count - 1);
}

std::vector<SceneLayer> scene_at(const ProjectDocument& document, std::int64_t frame,
                                 const Facts& facts) {
  const int fps = fps_of(document);
  const auto visible = [&](const auto& item) {
    return project_frame(item.timeline_start_ms, fps) <= frame &&
           frame < project_frame(end_ms(item), fps);
  };
  std::vector<SceneLayer> layers;
  for (const Track& track : document.tracks) {
    track.visit([&](const auto& t) {
      if constexpr (requires { t.hidden; }) {
        if (raw(t.hidden)) return;
        if constexpr (requires { t.clips; }) {
          const auto& clips = raw(t.clips);
          const auto clip = std::ranges::find_if(clips, visible);  // never two at once
          if (clip == clips.end()) return;
          const SourceFacts& source = facts.at(clip->asset_id);
          layers.emplace_back(VideoLayer{
              .clip_id = clip->id,
              .asset_id = clip->asset_id,
              .source_frame = source_frame(*clip, frame, fps, source),
              .rect = contain_rect(source.width, source.height, raw(document.settings.width),
                                   raw(document.settings.height))});
        } else {
          for (const TextItem& item : raw(t.items)) {
            if (visible(item)) layers.emplace_back(TextLayer{item.id, item.text, raw(item.style)});
          }
        }
      }
    });
  }
  return layers;
}

ProjectDocument with_solo(const ProjectDocument& document, const std::set<std::string>& solo) {
  const auto is_solo = [&](const Track& track) { return solo.contains(track_id(track)); };
  ProjectDocument result = document;
  if (std::ranges::any_of(result.tracks, is_solo)) {
    std::erase_if(result.tracks, [&](const Track& track) { return !is_solo(track); });
  }
  return result;
}

}  // namespace editor
