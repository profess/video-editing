// What should be done to a clip's file before it is used (plan 29). The document only says what is
// wanted, the recipe; the files are a cache that `src/processing/` makes.
#pragma once

#include <string>

#include "document/rate.hpp"
#include "document/timeline.hpp"

namespace editor {

// What a clip's `processing` asks for; 0 or false is nothing. Nobody else unwraps the fields.
int stabilise_percent(const Clip& clip);
int picture_noise_percent(const Clip& clip);
bool is_deinterlaced(const Clip& clip);
bool has_smooth_motion(const Clip& clip);
int isolate_voice_percent(const Clip& clip);
/// Whether it asks for anything that changes the picture.
bool has_picture_processing(const Clip& clip);
/// Changes what is asked for. Takes `processing` away if nothing is left.
void set_processing(Clip& clip, Processing wanted);

/// `person` is the outline of the persons, a grey video.
enum class MadeKind { picture, sound, person };

struct RecipeFacts {
  Rate source;
  int project_fps = 60;
  bool can_smooth_motion = false;
};
/// Canonical text of the fields that matter for this kind, or empty: "deinterlace;stabilise=50;
/// smooth=2". That of a person is the recipe of the picture it is found in, and then "person=1".
std::string recipe_of(const Clip& clip, MadeKind kind, const RecipeFacts& facts);

/// How many times the pictures of the source smooth slow motion needs: 2 or 4, or 1 if the file
/// has enough.
int smooth_factor(const Clip& clip, Rate source, int project_fps);

/// Times of the original.
struct MadeRange {
  Ms start_ms = 0;
  Ms end_ms = 0;
};
/// What the clip shows, with its transitions, and 2 s more on both sides; then outwards to full
/// 10 s, within the file. So a small trim needs no new file.
MadeRange made_range(const Clip& clip, Ms before_ms, Ms after_ms, Ms asset_duration_ms);

}  // namespace editor
