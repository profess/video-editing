// What a clip's optional fields mean, and the arithmetic of its speed. Nobody else unwraps them.
#pragma once

#include <string>

#include "document/timeline.hpp"

namespace editor {

int speed_percent(const Clip& clip);
int volume_percent(const Clip& clip);
bool is_muted(const Clip& clip);
/// The sound of a clip is heard at speeds from 25 to 400 percent, with its pitch kept (plan 25).
/// With points ask `is_line_heard`.
bool is_speed_heard(const Clip& clip);
/// Muted, at volume 0, at a constant speed that isn't heard, or with points but without a line that
/// is heard.
bool is_silent(const Clip& clip);
/// From -100, left, to 100, right.
int pan_percent(const Clip& clip);
Channels channels_of(const Clip& clip);
int opacity_percent(const Clip& clip);
int scale_percent(const Clip& clip);
int x_percent(const Clip& clip);
int y_percent(const Clip& clip);
int rotation_degrees(const Clip& clip);
/// "contain", "cover" or "stretch".
std::string fit_of(const Clip& clip);
int brightness_percent(const Clip& clip);
int contrast_percent(const Clip& clip);
int saturation_percent(const Clip& clip);
int warmth_percent(const Clip& clip);
int shake_percent(const Clip& clip);
bool is_flipped_x(const Clip& clip);
bool is_flipped_y(const Clip& clip);
/// Switched off: neither seen nor heard, but it still takes up its place.
bool is_disabled(const Clip& clip);
/// Whether it has any property that only a clip on a video track can have.
bool has_video_properties(const Clip& clip);

struct TrackSound {
  int volume_percent = 100;
  int pan_percent = 0;
  int duck_percent = 0;
  bool operator==(const TrackSound&) const = default;
};
/// The usual values for an overlay track.
TrackSound sound_of(const Track& track);
/// Of the whole video.
int master_volume_percent(const ProjectDocument& document);

inline constexpr int kLeastSpeed = 10;
inline constexpr int kMostSpeed = 1600;

/// How long `source_ms` of a file last on the timeline.
constexpr Ms timeline_length(Ms source_ms, int speed_percent) {
  return divide(source_ms * 100, speed_percent);
}

/// Whether the length fits the speed, up to the rounding of the source times (plan 10 §4.1).
constexpr bool fits_speed(Ms source_ms, Ms length_ms, Ms speed_percent) {
  const Ms off = length_ms * speed_percent - source_ms * 100;
  return off <= 100 + speed_percent && -off <= 100 + speed_percent;
}

// Both conversions are measured from the clip's middle, so that rounding doesn't add up over many
// cuts (plan 10 §4.1).
/// The source time shown at timeline time `t`, limited to the clip's source range.
Ms source_at(const Clip& clip, Ms t);
/// Where source time `s` lies on the timeline, limited to the clip. With points the first time.
Ms timeline_at(const Clip& clip, Ms s);

/// The part of the clip from timeline time `from` to `to`; both inside it or at its edges.
Clip piece(const Clip& clip, Ms from, Ms to);
/// Where one clip became two, the sound doesn't fade at the cut, and the cut is hard.
void mark_split(Clip& left, Clip& right);
/// Changes the source range and keeps the speed. Not for clips with points.
void set_source_range(Clip& clip, Ms in, Ms out);
/// Changes the speed and keeps the source range. Removes points.
void set_speed(Clip& clip, int percent);

struct Fades {
  Ms in = 0;
  Ms out = 0;
};
/// The fades of the sound that fit the clip. The one at the end goes first.
Fades fades_of(const Clip& clip);

}  // namespace editor
