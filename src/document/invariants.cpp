#include "document/invariants.hpp"

#include <algorithm>
#include <string>
#include <unordered_set>

#include "document/animation.hpp"
#include "document/canvas.hpp"
#include "document/effects.hpp"
#include "document/generic.hpp"
#include "document/masks.hpp"
#include "document/processing.hpp"
#include "document/properties.hpp"
#include "document/sound_effects.hpp"
#include "document/text.hpp"
#include "document/time_map.hpp"
#include "document/transition_kinds.hpp"

namespace editor {
namespace {

using Ids = std::unordered_set<std::string>;

void require(bool condition, const std::string& message) {
  if (!condition) throw InvariantViolation(message);
}

void check_transition(const std::string& clip_id, const TransitionIn& transition) {
  const TransitionKind& kind = kind_of(transition);
  const std::string name = "clip " + clip_id + ": " + kind.type;
  const auto& angle = transition.angle_degrees.value();
  const auto& color = transition.color.value();
  const auto& easing = transition.easing.value();
  require(!angle || allows_angle(kind, angle->value()), name + " has an impossible angle");
  require(!color || kind.has_color, name + " has no colour");
  require(!easing || !kind.easing.empty(), name + " has no curve");
  const TransitionIn plain = normal(transition);
  require(angle.has_value() == plain.angle_degrees.value().has_value() &&
              color.has_value() == plain.color.value().has_value() &&
              easing.has_value() == plain.easing.value().has_value(),
          name + " stores a usual value");
}

void check_points(const Clip& clip, const std::vector<TimePoint>& points) {
  const std::string name = "clip " + clip.id + " has points ";
  require(points.size() >= 2 && points.size() <= kMaxTimePoints, name + "in an impossible number");
  require(points.front().at_ms == 0 && points.back().at_ms == duration_ms(clip),
          name + "that don't cover it");
  Ms least = points.front().source_ms;
  Ms most = least;
  for (std::size_t i = 0; i < points.size(); ++i) {
    least = std::min(least, points[i].source_ms);
    most = std::max(most, points[i].source_ms);
    const std::optional<bool>& jump = points[i].jump.value();
    require(!jump || *jump, name + "that store that there is no jump");
    if (i + 1 == points.size()) {
      require(!jump, name + "that end with a jump");
      break;
    }
    const Ms length = points[i + 1].at_ms - points[i].at_ms;
    require(length > 0, name + "out of order");
    require(!jump || length == 1, name + "with a long jump");
  }
  const bool still = least == most;
  require(still ? least >= clip.source_in_ms && most <= clip.source_out_ms &&
                      clip.source_out_ms - clip.source_in_ms == 1
                : least == clip.source_in_ms && most == clip.source_out_ms,
          name + "unlike its source range");
}

void check_properties(const Track& track, const Clip& clip) {
  if (is_audio(track)) {
    require(!has_video_properties(clip),
            "clip " + clip.id + " on an audio track has a property of the picture");
  }
  if (const auto& transition = clip.transition_in.value()) {
    require((transition->type.name() == "crossfade") == is_audio(track),
            "clip " + clip.id + " has a transition of the wrong kind");
    check_transition(clip.id, *transition);
  }
  const std::optional<Retime>& retime = clip.retime.value();
  if (!retime) return;
  const int speed = retime->speed_percent.value();
  const Ms source = clip.source_out_ms - clip.source_in_ms;
  if (retime->points.value()) {
    check_points(clip, *retime->points.value());
    const bool turned = direction(clip) == Direction::backwards && lines_of(clip).size() == 1;
    require(speed == 100 || (turned && fits_speed(source, retime->duration_ms, speed)),
            "clip " + clip.id + " has points unlike its speed");
    return;
  }
  require(speed != 100, "clip " + clip.id + " stores the usual speed");
  require(fits_speed(source, retime->duration_ms, speed),
          "clip " + clip.id + " has a length unlike its speed");
}

/// At least one, in order of time, all values possible.
void check_keyframes(const std::string& name, const std::vector<Keyframe>& keyframes,
                     Limits limits) {
  require(!keyframes.empty(), name + " has an animation without keyframes");
  for (std::size_t i = 0; i < keyframes.size(); ++i) {
    require(i == 0 || keyframes[i].at_ms > keyframes[i - 1].at_ms,
            name + " has keyframes out of order");
    require(keyframes[i].value >= limits.least && keyframes[i].value <= limits.most,
            name + " has a keyframe with an impossible value");
  }
}

/// The animations of an item; `constant` says whether a property also has a constant value.
void check_animations(const Track& track, ItemKind kind, const std::string& id,
                      const std::optional<std::vector<Animation>>& animations,
                      const auto& constant) {
  if (!animations) return;
  Ids properties;
  for (const Animation& animation : *animations) {
    const std::string property = animation.property.name();
    require(properties.insert(property).second, id + " animates " + property + " twice");
    require(can_animate(track, kind, property), id + " can't animate " + property);
    require(!constant(property), id + " animates " + property + " and has a constant value");
    check_keyframes(id, animation.keyframes, limits_of(kind, property));
  }
}

/// Nothing is stored that asks for nothing.
void check_processing(const Clip& clip) {
  const std::optional<Processing>& wanted = clip.processing.value();
  if (!wanted) return;
  require(has_picture_processing(clip) || isolate_voice_percent(clip) > 0,
          "clip " + clip.id + " stores processing without any");
  require(
      wanted->deinterlace.value().value_or(true) && wanted->smooth_motion.value().value_or(true),
      "clip " + clip.id + " stores processing that is off");
}

void check_mask(const std::string& name, const std::optional<Mask>& mask, bool of_effect) {
  if (!mask) return;
  const std::string problem = problem_of(*mask, of_effect);
  require(problem.empty(), name + " has a mask with " + problem);
}

/// Of the picture or of the sound; `settings` is the table of theirs.
template <class Effect>
void check_effects(const Clip& clip, const std::optional<std::vector<Effect>>& effects,
                   std::size_t most, const auto& settings) {
  if (!effects) return;
  require(!effects->empty() && effects->size() <= most,
          "clip " + clip.id + " has an impossible number of effects");
  for (const Effect& effect : *effects) {
    const std::string name = "clip " + clip.id + ": " + effect.type.name();
    require(!effect.enabled.value().value_or(false), name + " stores that it is on");
    for (const auto& setting : settings) {
      const std::optional<int> given = setting.given(effect);
      if (!given) continue;
      const std::optional<SettingRange>& range = kind_of(effect).*setting.range;
      require(range.has_value(), name + " has no " + setting.name);
      require(*given >= range->least && *given <= range->most, name + " has an impossible value");
      require(*given != range->preset, name + " stores a usual value");
    }
    if constexpr (requires { effect.mask; }) {
      if (const auto& keyframes = effect.amount_keyframes.value()) {
        require(kind_of(effect).amount.has_value(), name + " has no amount to animate");
        require(!effect.amount_percent.value(),
                name + " animates its amount and has a constant one");
        check_keyframes(name, *keyframes, amount_limits(kind_of(effect)));
      }
      check_mask(name, effect.mask.value(), true);
    }
  }
}

/// Video and audio tracks: the same rules, plus the asset must have what the track plays.
void check_clips(const Track& track, Ms min_ms, Ids& ids, const std::vector<AssetInfo>& assets) {
  Ms previous_end = 0;
  Ms previous_start = -1;
  for (const Clip& clip : *clips_of(track)) {
    require(ids.insert(clip.id).second, "duplicate id " + clip.id);
    require(clip.timeline_start_ms >= 0, "clip " + clip.id + " has a negative time");
    require(clip.source_out_ms > clip.source_in_ms, "clip " + clip.id + " shows nothing");
    check_properties(track, clip);
    check_effects(clip, clip.effects.value(), kMaxEffects, effect_settings());
    check_effects(clip, clip.sound_effects.value(), kMaxSoundEffects, sound_effect_settings());
    check_processing(clip);
    check_mask("clip " + clip.id, clip.mask.value(), false);
    check_animations(
        track, ItemKind::clip, "clip " + clip.id, clip.animations.value(),
        [&](const std::string& property) { return clip_property(property).has_constant(clip); });
    require(duration_ms(clip) >= min_ms, "clip " + clip.id + " is shorter than one frame");
    require(clip.timeline_start_ms >= previous_start,
            "clips on track " + track_id(track) + " are not sorted by start");
    require(clip.timeline_start_ms >= previous_end,
            "clip " + clip.id + " overlaps the previous clip");
    const AssetInfo* asset = find_asset(assets, clip.asset_id);
    require(asset != nullptr, "clip " + clip.id + " references unknown asset " + clip.asset_id);
    const SourceLimits limits = source_limits(*asset);
    require(clip.source_in_ms >= limits.least && clip.source_out_ms <= limits.most,
            "clip " + clip.id + " source range exceeds asset duration");
    require(!asset->is_still || !has_time_map(clip), "clip " + clip.id + " is a still with points");
    if (is_audio(track)) {
      require(asset->has_audio, "clip " + clip.id + " on an audio track has no audio");
    } else {
      require(asset->has_video, "clip " + clip.id + " on a video track has no video");
    }
    previous_start = clip.timeline_start_ms;
    previous_end = end_ms(clip);
  }
}

void check_words(const TextItem& item) {
  const std::optional<std::vector<WordTime>>& words = item.words.value();
  if (!words) return;
  require(words->size() == split_words(item.text).size(),
          "text " + item.id + " has times for another number of words");
  Ms previous_end = 0;
  for (const WordTime& word : *words) {
    require(word.start_ms >= previous_end, "text " + item.id + " has words that overlap");
    require(word.end_ms > word.start_ms, "text " + item.id + " has a word without a length");
    previous_end = word.end_ms;
  }
  require(previous_end <= item.duration_ms, "text " + item.id + " has a word after its end");
}

void check_items(const Track& track, Ms min_ms, Ids& ids) {
  Ms previous_start = -1;
  for (const TextItem& item : *items_of(track)) {
    require(ids.insert(item.id).second, "duplicate id " + item.id);
    require(item.timeline_start_ms >= 0, "text " + item.id + " has a negative time");
    require(item.duration_ms >= min_ms, "text " + item.id + " is shorter than one frame");
    check_animations(track, ItemKind::text, "text " + item.id, item.animations.value(),
                     [](const std::string&) { return false; });
    check_words(item);
    require(item.timeline_start_ms >= previous_start,
            "items on track " + track_id(track) + " are not sorted by start");
    previous_start = item.timeline_start_ms;
  }
}

bool has_constant(const ShapeStyle& style, const std::string& property) {
  if (property == "opacity_percent") return style.opacity_percent.value().has_value();
  if (property == "x_percent") return style.x_percent.value().has_value();
  if (property == "y_percent") return style.y_percent.value().has_value();
  return false;
}

void check_shapes(const Track& track, Ms min_ms, Ids& ids) {
  Ms previous_start = -1;
  for (const ShapeItem& shape : shapes_of(track)) {
    require(ids.insert(shape.id).second, "duplicate id " + shape.id);
    require(shape.timeline_start_ms >= 0, "shape " + shape.id + " has a negative time");
    require(shape.duration_ms >= min_ms, "shape " + shape.id + " is shorter than one frame");
    check_animations(
        track, ItemKind::shape, "shape " + shape.id, shape.animations.value(),
        [&](const std::string& property) { return has_constant(shape.style, property); });
    require(shape.timeline_start_ms >= previous_start,
            "shapes on track " + track_id(track) + " are not sorted by start");
    previous_start = shape.timeline_start_ms;
  }
}

}  // namespace

void validate_document(const ProjectDocument& document, const std::vector<AssetInfo>& assets) {
  // `parse_document` refuses these, so the project would never open again.
  const ProjectSettings& settings = document.settings;
  require(raw(settings.width) % 2 == 0 && raw(settings.height) % 2 == 0,
          "width and height must be even");
  require(!is_too_heavy(raw(settings.width), raw(settings.height), raw(settings.fps)),
          "the project has too many pixels per second");
  require(std::any_of(document.tracks.begin(), document.tracks.end(), is_video),
          "expected at least one video track");
  Ids ids;
  for (const Track& track : document.tracks) {
    require(ids.insert(track_id(track)).second, "duplicate track id " + track_id(track));
  }
  require(std::ranges::count_if(document.tracks, is_caption_track) <= 1,
          "expected at most one caption track");
  const Ms min_ms = min_duration_ms(document);
  for (const Track& track : document.tracks) {
    if (is_overlay(track)) {
      check_items(track, min_ms, ids);
      check_shapes(track, min_ms, ids);
    } else {
      check_clips(track, min_ms, ids, assets);
    }
  }
}

}  // namespace editor
