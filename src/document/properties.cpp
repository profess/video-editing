#include "document/properties.hpp"

#include <algorithm>

#include "document/generic.hpp"
#include "document/processing.hpp"
#include "document/time_map.hpp"

namespace editor {
namespace {

template <class Field, class Value>
Value or_default(const Field& field, Value preset) {
  const auto& value = field.value();
  return value ? static_cast<Value>(raw(*value)) : preset;
}

bool is_picture_animated(const Clip& clip) {
  const auto& animations = clip.animations.value();
  return animations && std::ranges::any_of(*animations, [](const Animation& animation) {
           return animation.property.name() != "volume_percent";
         });
}

}  // namespace

int speed_percent(const Clip& clip) {
  const std::optional<Retime>& retime = clip.retime.value();
  return retime ? retime->speed_percent.value() : 100;
}

int volume_percent(const Clip& clip) { return or_default(clip.volume_percent, 100); }
bool is_muted(const Clip& clip) { return or_default(clip.muted, false); }
bool is_speed_heard(const Clip& clip) {
  return speed_percent(clip) >= 25 && speed_percent(clip) <= 400;
}
bool is_silent(const Clip& clip) {
  if (is_muted(clip) || volume_percent(clip) == 0) return true;
  if (!has_time_map(clip)) return !is_speed_heard(clip);
  return std::ranges::none_of(lines_of(clip),
                              [&](const TimeLine& line) { return is_line_heard(clip, line); });
}
int pan_percent(const Clip& clip) { return or_default(clip.pan_percent, 0); }
Channels channels_of(const Clip& clip) {
  return clip.channels.value().value_or(Channels::make<"stereo">());
}
int opacity_percent(const Clip& clip) { return or_default(clip.opacity_percent, 100); }
int scale_percent(const Clip& clip) { return or_default(clip.scale_percent, 100); }
int x_percent(const Clip& clip) { return or_default(clip.x_percent, 0); }
int y_percent(const Clip& clip) { return or_default(clip.y_percent, 0); }
int rotation_degrees(const Clip& clip) { return or_default(clip.rotation_degrees, 0); }
std::string fit_of(const Clip& clip) {
  const std::optional<ClipFit>& fit = clip.fit.value();
  return fit ? fit->name() : "contain";
}
int brightness_percent(const Clip& clip) { return or_default(clip.brightness_percent, 0); }
int contrast_percent(const Clip& clip) { return or_default(clip.contrast_percent, 0); }
int saturation_percent(const Clip& clip) { return or_default(clip.saturation_percent, 0); }
int warmth_percent(const Clip& clip) { return or_default(clip.warmth_percent, 0); }
int shake_percent(const Clip& clip) { return or_default(clip.shake_percent, 0); }
bool is_flipped_x(const Clip& clip) { return or_default(clip.flip_x, false); }
bool is_flipped_y(const Clip& clip) { return or_default(clip.flip_y, false); }
bool is_disabled(const Clip& clip) { return or_default(clip.disabled, false); }

bool has_video_properties(const Clip& clip) {
  return clip.retime.value() || clip.opacity_percent.value() || clip.scale_percent.value() ||
         clip.x_percent.value() || clip.y_percent.value() || clip.rotation_degrees.value() ||
         clip.fit.value() || clip.brightness_percent.value() || clip.contrast_percent.value() ||
         clip.saturation_percent.value() || clip.warmth_percent.value() ||
         clip.shake_percent.value() || clip.flip_x.value() || clip.flip_y.value() ||
         clip.effects.value() || clip.mask.value() || is_picture_animated(clip) ||
         has_picture_processing(clip);
}

TrackSound sound_of(const Track& track) {
  return track.visit([](const auto& t) -> TrackSound {
    if constexpr (requires { t.duck_percent; }) {
      return {or_default(t.volume_percent, 100), or_default(t.pan_percent, 0),
              or_default(t.duck_percent, 0)};
    } else {
      return {};
    }
  });
}

int master_volume_percent(const ProjectDocument& document) {
  const std::optional<ProjectSound>& sound = document.sound.value();
  return sound ? or_default(sound->volume_percent, 100) : 100;
}

Ms source_at(const Clip& clip, Ms t) {
  if (has_time_map(clip)) return source_on_lines(clip, t - clip.timeline_start_ms);
  const Ms in = clip.source_in_ms;
  const Ms out = clip.source_out_ms;
  const Ms from_middle = 2 * (t - clip.timeline_start_ms) - duration_ms(clip);
  // Counted from the in point, which is below 0 if the start of a still was pulled out.
  const Ms doubled = (out - in) * 100 + from_middle * speed_percent(clip);
  return std::clamp(in + divide(std::max<Ms>(0, doubled), 200), in, out);
}

Ms timeline_at(const Clip& clip, Ms s) {
  if (has_time_map(clip)) return clip.timeline_start_ms + first_time_of(clip, s);
  const Ms speed = speed_percent(clip);
  const Ms length = duration_ms(clip);
  const Ms from_middle = (2 * s - clip.source_in_ms - clip.source_out_ms) * 100;
  const Ms at = divide(std::max<Ms>(0, from_middle + length * speed), 2 * speed);
  return clip.timeline_start_ms + std::min(at, length);
}

Clip piece(const Clip& clip, Ms from, Ms to) {
  if (has_time_map(clip)) return piece_of_lines(clip, from, to);
  Clip result = clip;
  result.timeline_start_ms = from;
  // An edge that doesn't change keeps its exact source time.
  if (from != clip.timeline_start_ms) result.source_in_ms = source_at(clip, from);
  if (to != end_ms(clip)) result.source_out_ms = source_at(clip, to);
  if (result.source_out_ms <= result.source_in_ms) {  // a frame at 24 % or slower
    result.source_out_ms = std::min(result.source_in_ms + 1, clip.source_out_ms);
    result.source_in_ms = result.source_out_ms - 1;
  }
  if (clip.retime.value()) {
    result.retime = std::optional(Retime{SpeedPercent(speed_percent(clip)), to - from, {}});
  }
  return result;
}

void mark_split(Clip& left, Clip& right) {
  left.fade_out_ms = FadeOut{};
  right.fade_in_ms = FadeIn{};
  right.transition_in = std::optional<TransitionIn>();
}

void set_source_range(Clip& clip, Ms in, Ms out) {
  clip.source_in_ms = in;
  clip.source_out_ms = out;
  set_speed(clip, speed_percent(clip));
}

void set_speed(Clip& clip, int percent) {
  if (percent == 100) {
    clip.retime = std::optional<Retime>();
    return;
  }
  const Ms length = timeline_length(clip.source_out_ms - clip.source_in_ms, percent);
  clip.retime = std::optional(Retime{SpeedPercent(percent), length, {}});
}

Fades fades_of(const Clip& clip) {
  const Ms length = duration_ms(clip);
  const Ms out = std::min(or_default(clip.fade_out_ms, Ms{0}), length);
  return {std::min(or_default(clip.fade_in_ms, Ms{0}), length - out), out};
}

}  // namespace editor
