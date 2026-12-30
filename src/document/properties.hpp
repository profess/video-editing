// What a clip's optional fields mean, and the arithmetic of its speed. Nobody else unwraps them.
#pragma once

#include <string>

#include "document/timeline.hpp"

namespace editor {

int speed_percent(const Clip& clip);
int volume_percent(const Clip& clip);
bool is_muted(const Clip& clip);
/// Muted, at volume 0, or at a speed other than 100 % (DECISIONS 050).
bool is_silent(const Clip& clip);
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

/// How long `source_ms` of a file last on the timeline.
constexpr Ms timeline_length(Ms source_ms, int speed_percent) {
  return divide(source_ms * 100, speed_percent);
}

// Both conversions are measured from the clip's middle, so that rounding doesn't add up over many
// cuts (plan 10 §4.1).
/// The source time shown at timeline time `t`, limited to the clip's source range.
Ms source_at(const Clip& clip, Ms t);
/// Where source time `s` lies on the timeline, limited to the clip.
Ms timeline_at(const Clip& clip, Ms s);

/// The part of the clip from timeline time `from` to `to`; both inside it or at its edges.
Clip piece(const Clip& clip, Ms from, Ms to);
/// Where one clip became two, the sound doesn't fade at the cut, and the cut is hard.
void mark_split(Clip& left, Clip& right);
/// Changes the source range and keeps the speed.
void set_source_range(Clip& clip, Ms in, Ms out);
/// Changes the speed and keeps the source range.
void set_speed(Clip& clip, int percent);

struct Fades {
  Ms in = 0;
  Ms out = 0;
};
/// The fades of the sound that fit the clip. The one at the end goes first.
Fades fades_of(const Clip& clip);

}  // namespace editor
