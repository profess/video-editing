#include "playback/scene.hpp"

#include <algorithm>

#include "document/animation.hpp"
#include "document/effects.hpp"
#include "document/generic.hpp"
#include "document/properties.hpp"
#include "document/text_style.hpp"
#include "playback/shake.hpp"

namespace editor {

int fps_of(const ProjectDocument& document) { return raw(document.settings.fps); }

std::int64_t frame_count(const ProjectDocument& document) {
  return project_frame(duration_ms(document), fps_of(document));
}

Facts facts_of(const std::vector<AssetInfo>& assets) {
  Facts facts;
  for (const AssetInfo& asset : assets) {
    SourceFacts source{.rate = {asset.fps_num, asset.fps_den},
                       .duration_ms = asset.duration_ms,
                       .width = asset.width,
                       .height = asset.height,
                       .has_video = asset.has_video,
                       .has_audio = asset.has_audio,
                       .is_still = asset.is_still,
                       .transparent_permille = asset.transparent_permille};
    if (asset.is_still) {
      source.frame_count = 1;
    } else if (asset.has_video) {
      source.frame_count = std::max<std::int64_t>(
          1, divide(asset.duration_ms * asset.fps_num, std::int64_t{1000} * asset.fps_den));
    }
    facts[asset.id] = source;
  }
  return facts;
}

std::int64_t source_frame(const Clip& clip, std::int64_t frame, int fps, const SourceFacts& facts) {
  const std::int64_t first = project_frame(clip.timeline_start_ms, fps);
  // From the clip's start, so that its first frame is its in point (DECISIONS 018).
  const std::int64_t hundredths =
      clip.source_in_ms * fps * 100 + (frame - first) * 1000 * speed_percent(clip);
  const std::int64_t index =
      divide(hundredths * facts.rate.num, std::int64_t{100'000} * fps * facts.rate.den);
  return std::clamp<std::int64_t>(index, 0, facts.frame_count - 1);
}

Look look_of(const Clip& clip, double source_ms) {
  const auto value = [&](const char* property, int constant) {
    return value_at(clip, property, source_ms, constant) / 100;
  };
  return {.brightness = value("brightness_percent", brightness_percent(clip)),
          .contrast = value("contrast_percent", contrast_percent(clip)),
          .saturation = value("saturation_percent", saturation_percent(clip)),
          .warmth = value("warmth_percent", warmth_percent(clip))};
}

LayerEffect layer_effect(const Effect& effect, double source_ms) {
  return {.kind = &kind_of(effect), .values = values_of(effect, source_ms)};
}

bool covers(const VideoLayer& layer, int canvas_width, int canvas_height) {
  const bool transparent = std::ranges::any_of(
      layer.effects, [](const LayerEffect& effect) { return effect.kind->transparent; });
  return !layer.mask && !transparent && covers(layer.place, canvas_width, canvas_height);
}

TransitionWindow transition_window(const Clip& clip, const ActiveTransition& transition, int fps) {
  const Ms half = transition.duration_ms / 2;
  return {project_frame(clip.timeline_start_ms - half, fps),
          project_frame(clip.timeline_start_ms + half, fps)};
}

std::int64_t first_frame(const std::vector<Clip>& clips, std::size_t i, int fps, Ms min_ms) {
  const auto transition = active_transition(clips, i, min_ms);
  if (!transition) return project_frame(clips[i].timeline_start_ms, fps);
  const TransitionWindow window = transition_window(clips[i], *transition, fps);
  // A dip shows the clip from its middle on, where the progress reaches a half.
  const std::int64_t frames = window.end - window.first;
  return transition->type.name() == "dissolve" ? window.first : window.first + frames / 2;
}

namespace {

/// The exact time of the source at a frame, which may lie outside the clip.
double source_ms_at(const Clip& clip, std::int64_t frame, int fps) {
  const auto since = static_cast<double>(frame - project_frame(clip.timeline_start_ms, fps));
  return static_cast<double>(clip.source_in_ms) + since * 1000 / fps * speed_percent(clip) / 100;
}

/// Moves the picture, and makes it larger so that its edges stay outside.
void shake(Placement& place, const Clip& clip, double source_ms, int width, int height) {
  const double amount = shake_percent(clip) / 100.0;
  if (amount == 0) return;
  const Jolt jolt = shake_at(clip.asset_id, source_ms);
  place.centre_x += jolt.x * amount * 0.04 * width;
  place.centre_y += jolt.y * amount * 0.04 * height;
  place.width *= 1 + 0.08 * amount;
  place.height *= 1 + 0.08 * amount;
}

/// What a video track shows at a frame.
class TrackScene {
 public:
  TrackScene(const ProjectDocument& document, std::int64_t frame, const Facts& facts)
      : fps_(fps_of(document)),
        width_(raw(document.settings.width)),
        height_(raw(document.settings.height)),
        min_ms_(min_duration_ms(document)),
        frame_(frame),
        facts_(facts) {}

  void add(const std::vector<Clip>& clips, std::vector<SceneLayer>& layers) const {
    for (std::size_t i = 0; i < clips.size(); ++i) {
      const auto transition = active_transition(clips, i, min_ms_);
      if (!transition) continue;
      const TransitionWindow window = transition_window(clips[i], *transition, fps_);
      if (frame_ < window.first || frame_ >= window.end) continue;
      add_transition(clips[i], *transition, window.progress(frame_), layers);
      return;
    }
    const auto clip = std::ranges::find_if(clips, [&](const Clip& c) {  // never two at once
      return !is_disabled(c) && project_frame(c.timeline_start_ms, fps_) <= frame_ &&
             frame_ < project_frame(end_ms(c), fps_);
    });
    if (clip != clips.end()) layers.emplace_back(layer(*clip));
  }

 private:
  VideoLayer layer(const Clip& clip) const {
    const SourceFacts& source = facts_.at(clip.asset_id);
    const double source_ms = source_ms_at(clip, frame_, fps_);
    VideoLayer result{
        .clip_id = clip.id,
        .asset_id = clip.asset_id,
        .source_frame = source_frame(clip, frame_, fps_, source),
        .place = placement_of(clip, source.width, source.height, width_, height_, source_ms),
        .speed_percent = speed_percent(clip),
        .look = look_of(clip, source_ms),
        .source_ms = source_ms,
        .transparent_permille = source.transparent_permille};
    // Before the start and after the end the file's first or last picture is held, and with it
    // what is known about that one.
    const double shown_ms =
        source.is_still ? source_ms
                        : std::clamp(source_ms, 0.0, static_cast<double>(source.duration_ms));
    const auto masked = [&](const std::optional<Mask>& mask) {
      return mask ? mask_now(*mask, result.place, shown_ms) : std::nullopt;
    };
    result.mask = masked(clip.mask.value());
    for (const Effect& effect : effects_of(clip)) {
      if (does_nothing(effect, source_ms)) continue;
      result.effects.push_back(layer_effect(effect, source_ms));
      result.effects.back().mask = masked(effect.mask.value());
    }
    shake(result.place, clip, source_ms, width_, height_);
    return result;
  }

  void add_transition(const Clip& clip, const ActiveTransition& transition, double progress,
                      std::vector<SceneLayer>& layers) const {
    if (transition.type.name() == "dissolve") {
      VideoLayer out = layer(*transition.before);
      VideoLayer in = layer(clip);
      // What sticks out behind the new picture fades instead of vanishing at the end.
      const bool hides = in.transparent_permille <= kOpaquePermille && covers(in, width_, height_);
      if (!hides) out.place.opacity *= 1 - progress;
      in.place.opacity *= progress;
      layers.emplace_back(std::move(out));
      layers.emplace_back(std::move(in));
      return;
    }
    const bool before = progress < 0.5;
    layers.emplace_back(layer(before ? *transition.before : clip));
    layers.emplace_back(SolidLayer{.white = transition.type.name() == "dip_to_white",
                                   .opacity = before ? 2 * progress : 2 - 2 * progress});
  }

  int fps_;
  int width_;
  int height_;
  Ms min_ms_;
  std::int64_t frame_;
  const Facts& facts_;
};

TextLayer text_layer(const TextItem& item, std::int64_t frame, int fps) {
  TextLayer layer{.item_id = item.id, .text = item.text, .style = raw(item.style)};
  const double at =
      static_cast<double>(frame) * 1000 / fps - static_cast<double>(item.timeline_start_ms);
  if (const auto* opacity = keyframes_of(item, "opacity_percent")) {
    layer.opacity = value_at(*opacity, at, limits_of(ItemKind::text, "opacity_percent")) / 100;
  }
  if (const auto* scale = keyframes_of(item, "scale_percent")) {
    layer.scale = value_at(*scale, at, limits_of(ItemKind::text, "scale_percent")) / 100;
  }
  layer.motion = text_motion(item, at);
  // Only then: each word means another image.
  if (has_highlight(layer.style)) layer.word = word_at(item, at);
  return layer;
}

}  // namespace

std::vector<SceneLayer> scene_at(const ProjectDocument& document, std::int64_t frame,
                                 const Facts& facts) {
  const int fps = fps_of(document);
  const auto visible = [&](const auto& item) {
    return project_frame(item.timeline_start_ms, fps) <= frame &&
           frame < project_frame(end_ms(item), fps);
  };
  const TrackScene track_scene(document, frame, facts);
  std::vector<SceneLayer> layers;
  for (const Track& track : document.tracks) {
    track.visit([&](const auto& t) {
      if constexpr (requires { t.hidden; }) {
        if (raw(t.hidden)) return;
        if constexpr (requires { t.clips; }) {
          track_scene.add(raw(t.clips), layers);
        } else {
          for (const ShapeItem& shape : shapes_of(track)) {
            if (!visible(shape)) continue;
            layers.emplace_back(shape_layer(shape, frame, fps, raw(document.settings.width),
                                            raw(document.settings.height)));
          }
          for (const TextItem& item : raw(t.items)) {
            if (visible(item)) layers.emplace_back(text_layer(item, frame, fps));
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
