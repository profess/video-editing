// Which pictures, shapes and texts belong on the screen at a frame.
#pragma once

#include <map>
#include <set>
#include <string>
#include <variant>
#include <vector>

#include "document/effects.hpp"
#include "document/transitions.hpp"
#include "playback/frames.hpp"
#include "playback/mask_place.hpp"
#include "playback/placement.hpp"
#include "playback/shape_place.hpp"
#include "playback/text_motion.hpp"

namespace editor {

/// What `scene_at` and `audio_plan` need to know about a media file.
struct SourceFacts {
  Rate rate;
  std::int64_t frame_count = 0;
  Ms duration_ms = 0;
  int width = 0;
  int height = 0;
  bool has_video = false;
  bool has_audio = false;
  bool is_still = false;
  int transparent_permille = 0;
};
using Facts = std::map<std::string, SourceFacts>;

Facts facts_of(const std::vector<AssetInfo>& assets);

/// What is done to a picture's colours, each from -1 to 1.
struct Look {
  double brightness = 0;
  double contrast = 0;
  double saturation = 0;
  double warmth = 0;
};
Look look_of(const Clip& clip, double source_ms);

/// An effect at a moment.
struct LayerEffect {
  const EffectKind* kind = nullptr;
  EffectValues values;
  /// Where it works; null for the whole picture.
  std::optional<MaskNow> mask = {};
};
/// At a time of the source, without a mask.
LayerEffect layer_effect(const Effect& effect, double source_ms);

struct VideoLayer {
  std::string clip_id;
  std::string asset_id;
  std::int64_t source_frame = 0;
  Placement place;
  /// At this moment, never below 0. While the picture stands still, that of what follows.
  int speed_percent = 100;
  Look look = {};
  /// What is shown of the picture; null for all of it. Comes before the effects.
  std::optional<MaskNow> mask = {};
  /// Only those that do something at this time, in order.
  std::vector<LayerEffect> effects = {};
  /// The exact time of the source, for effects that move.
  double source_ms = 0;
  /// How much of a still isn't opaque.
  int transparent_permille = 0;
  /// Whether earlier pictures of the file come next.
  bool backwards = false;
  /// How often a loop has started again before this frame.
  int round = 0;
  /// Whether the clip runs backwards anywhere. Then its decoder keeps more pictures.
  bool ever_backwards = false;
};
/// Hides everything below it, but for a still that isn't opaque.
bool covers(const VideoLayer& layer, int canvas_width, int canvas_height);

/// One colour over the whole canvas.
struct SolidLayer {
  std::string color = "#000000";
  double opacity = 1;
};
/// Both clips of a transition that a shader mixes into one picture.
struct TransitionLayer {
  /// With their own place, opacity, look and effects.
  VideoLayer before, after;
  /// The case in transition.frag.
  int code = 0;
  /// After the curve.
  double progress = 0;
  /// Degrees, 0 to the right, 90 down.
  double angle = 0;
};
struct TextLayer {
  std::string item_id;
  std::string text;
  TextStyle style;
  double opacity = 1;
  /// Of letters and box together, about their middle. Absent if it isn't animated.
  std::optional<double> scale = {};
  /// On top of opacity and scale.
  TextMotion motion = {};
  /// Index of the word being said, if it looks different.
  std::optional<int> word = {};
};
using SceneLayer = std::variant<VideoLayer, TransitionLayer, SolidLayer, ShapeLayer, TextLayer>;

/// The file's frame shown at project frame `frame`. The clip's first frame shows its in point,
/// and before and after the clip its file goes on, as transitions need it.
std::int64_t source_frame(const Clip& clip, std::int64_t frame, int fps, const SourceFacts& facts);

/// How a clip plays at a frame, for getting its pictures ready.
struct Motion {
  int speed_percent = 100;
  bool backwards = false;
  int round = 0;
};
Motion motion_at(const Clip& clip, std::int64_t frame, int fps);

/// The frame at which the next round of a loop begins; null if there is none.
std::optional<std::int64_t> next_round(const Clip& clip, std::int64_t frame, int fps);

/// The frames during which a transition plays: from `first` up to, but not including, `end`.
struct TransitionWindow {
  std::int64_t first = 0;
  std::int64_t end = 0;
  /// How far it is, between 0 and 1.
  double progress(std::int64_t frame) const {
    return static_cast<double>(frame - first + 1) / static_cast<double>(end - first + 1);
  }
};
TransitionWindow transition_window(const Clip& clip, const ActiveTransition& transition, int fps);

/// The first frame that shows clips[i], which a transition may move away from its start.
std::int64_t first_frame(const std::vector<Clip>& clips, std::size_t i, int fps, Ms min_ms);

/// The visible layers, bottom to top. Throws std::out_of_range for an asset without facts.
std::vector<SceneLayer> scene_at(const ProjectDocument& document, std::int64_t frame,
                                 const Facts& facts);

/// The document with only the solo tracks, or as it is if there are none.
ProjectDocument with_solo(const ProjectDocument& document, const std::set<std::string>& solo);

}  // namespace editor
