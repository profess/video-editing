#include "playback/scene.hpp"

#include <algorithm>
#include <cmath>

#include "document/animation.hpp"
#include "document/effects.hpp"
#include "document/generic.hpp"
#include "document/properties.hpp"
#include "document/text_style.hpp"
#include "document/time_map.hpp"
#include "document/transition_kinds.hpp"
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

namespace {

/// A moment of a clip with points.
struct Moment {
  std::vector<TimeLine> lines;
  std::size_t line = 0;
  /// Since the clip's start, in ms times fps: whole at every frame.
  std::int64_t scaled = 0;
  int round = 0;

  const TimeLine& now() const { return lines[line]; }
};

Moment moment_at(const Clip& clip, std::int64_t frame, int fps) {
  Moment moment{.lines = lines_of(clip)};
  moment.scaled = (frame - project_frame(clip.timeline_start_ms, fps)) * 1000;
  while (moment.line + 1 < moment.lines.size() && moment.scaled >= moment.now().end_ms * fps) {
    ++moment.line;
  }
  if (moment.now().jump) {  // it shows where it leads to
    ++moment.line;
    moment.scaled = moment.now().at_ms * fps;
  }
  for (std::size_t i = 0; i < moment.line; ++i) moment.round += moment.lines[i].jump ? 1 : 0;
  return moment;
}

/// The file's frame for a clip with points (plan 27 §4.7).
std::int64_t frame_on_lines(const Clip& clip, std::int64_t frame, int fps,
                            const SourceFacts& facts) {
  /// The frame nearest to `part / whole` ms. The products don't fit into 64 bits.
  const auto nearest = [&](__int128 part, __int128 whole) {
    const __int128 a = std::max<__int128>(part, 0) * facts.rate.num;
    const __int128 b = whole * 1000 * facts.rate.den;
    return static_cast<std::int64_t>((2 * a + b) / (2 * b));
  };
  const Moment moment = moment_at(clip, frame, fps);
  const TimeLine& line = moment.now();
  const std::int64_t whole = line.length() * fps;
  const __int128 part = static_cast<__int128>(line.source_ms) * whole +
                        static_cast<__int128>(line.source_end_ms - line.source_ms) *
                            (moment.scaled - line.at_ms * fps);
  std::int64_t shown = nearest(part, whole);
  const bool only_freeze = std::ranges::all_of(moment.lines, [&](const TimeLine& l) {
    return l.stands_still() && l.source_ms == line.source_ms;
  });
  if (only_freeze) {
    if (line.source_ms == clip.source_out_ms) --shown;
  } else {
    // A range ends before its out point, so backwards it begins one picture before it.
    if (line.goes_down()) --shown;
    const bool inside = frame >= project_frame(clip.timeline_start_ms, fps) &&
                        frame < project_frame(end_ms(clip), fps);
    if (inside || line.stands_still()) {
      const std::int64_t first = nearest(clip.source_in_ms, 1);
      shown = std::clamp(shown, first, std::max(first, nearest(clip.source_out_ms, 1) - 1));
    }
  }
  return std::clamp<std::int64_t>(shown, 0, facts.frame_count - 1);
}

}  // namespace

Motion motion_at(const Clip& clip, std::int64_t frame, int fps) {
  if (!has_time_map(clip)) return {.speed_percent = speed_percent(clip)};
  const Moment moment = moment_at(clip, frame, fps);
  Motion motion{.round = moment.round};
  for (std::size_t i = moment.line; i < moment.lines.size(); ++i) {
    const TimeLine& line = moment.lines[i];
    if (line.jump) break;
    if (line.stands_still()) continue;
    motion.speed_percent = std::max(1, std::abs(line_speed(line)));
    motion.backwards = line.goes_down();
    break;
  }
  return motion;
}

std::optional<std::int64_t> next_round(const Clip& clip, std::int64_t frame, int fps) {
  const std::int64_t first = project_frame(clip.timeline_start_ms, fps);
  const std::optional<Ms> jump =
      next_jump(clip, std::max<std::int64_t>(frame - first, 0) * 1000 / fps);
  if (!jump) return std::nullopt;
  return first + (*jump * fps + 999) / 1000;  // the first frame that isn't before it
}

std::int64_t source_frame(const Clip& clip, std::int64_t frame, int fps, const SourceFacts& facts) {
  if (has_time_map(clip)) return frame_on_lines(clip, frame, fps, facts);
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
  // These show the clip from their middle on, where the progress reaches a half without a curve.
  const std::int64_t frames = window.end - window.first;
  return shows_one_clip(kind_of(*transition->asked)) ? window.first + frames / 2 : window.first;
}

namespace {

/// The exact time of the source at a frame, which may lie outside the clip.
double source_ms_at(const Clip& clip, std::int64_t frame, int fps) {
  if (has_time_map(clip)) {
    const Moment moment = moment_at(clip, frame, fps);
    const TimeLine& line = moment.now();
    const double since = static_cast<double>(moment.scaled) / fps - static_cast<double>(line.at_ms);
    return static_cast<double>(line.source_ms) +
           since * static_cast<double>(line.source_end_ms - line.source_ms) /
               static_cast<double>(line.length());
  }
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

/// After the clip's own.
void add_effect(VideoLayer& layer, const std::string& type, double amount) {
  Effect effect{.type = EffectType::from_string(type).value()};
  effect.amount_percent = IntBetween<-100, 100>(static_cast<int>(std::lround(amount)));
  if (!does_nothing(effect, 0)) layer.effects.push_back(layer_effect(effect, 0));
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
    const Motion motion = motion_at(clip, frame_, fps_);
    VideoLayer result{
        .clip_id = clip.id,
        .asset_id = clip.asset_id,
        .source_frame = source_frame(clip, frame_, fps_, source),
        .place = placement_of(clip, source.width, source.height, width_, height_, source_ms),
        .speed_percent = motion.speed_percent,
        .look = look_of(clip, source_ms),
        .source_ms = source_ms,
        .transparent_permille = source.transparent_permille,
        .backwards = motion.backwards,
        .round = motion.round,
        .ever_backwards = runs_backwards(clip)};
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
    const TransitionKind& kind = kind_of(*transition.asked);
    const TransitionValues values = values_of(*transition.asked);
    progress = eased(values.easing, progress);
    // 0 at both ends, 1 in the middle.
    const double strength = 1 - std::abs(2 * progress - 1);
    if (kind.code != 0) {
      layers.emplace_back(TransitionLayer{.before = layer(*transition.before),
                                          .after = layer(clip),
                                          .code = kind.code,
                                          .progress = progress,
                                          .angle = static_cast<double>(values.angle)});
      return;
    }
    if (!shows_one_clip(kind)) {
      VideoLayer out = layer(*transition.before);
      VideoLayer in = layer(clip);
      if (kind.type == "blur_dissolve") {
        add_effect(out, "blur", 60 * strength);
        add_effect(in, "blur", 60 * strength);
      }
      // What sticks out behind the new picture fades instead of vanishing at the end.
      const bool hides = in.transparent_permille <= kOpaquePermille && covers(in, width_, height_);
      if (!hides) out.place.opacity *= 1 - progress;
      in.place.opacity *= progress;
      layers.emplace_back(std::move(out));
      layers.emplace_back(std::move(in));
      return;
    }
    const bool before = progress < 0.5;
    VideoLayer shown = layer(before ? *transition.before : clip);
    if (kind.type == "glitch_cut") {
      add_effect(shown, "glitch", 100 * strength);
      layers.emplace_back(std::move(shown));
      return;
    }
    layers.emplace_back(std::move(shown));
    layers.emplace_back(SolidLayer{.color = values.color, .opacity = strength});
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
