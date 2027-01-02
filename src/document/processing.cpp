#include "document/processing.hpp"

#include <algorithm>
#include <cstdlib>
#include <utility>

#include "document/generic.hpp"
#include "document/masks.hpp"
#include "document/time_map.hpp"

namespace editor {
namespace {

int percent(const Clip& clip, auto Processing::* field) {
  const std::optional<Processing>& wanted = clip.processing.value();
  if (!wanted) return 0;
  const auto& value = ((*wanted).*field).value();
  return value ? static_cast<int>(raw(*value)) : 0;
}

bool is_on(const Clip& clip, auto Processing::* field) {
  const std::optional<Processing>& wanted = clip.processing.value();
  return wanted && ((*wanted).*field).value().value_or(false);
}

}  // namespace

int stabilise_percent(const Clip& clip) { return percent(clip, &Processing::stabilise_percent); }
int picture_noise_percent(const Clip& clip) {
  return percent(clip, &Processing::picture_noise_percent);
}
bool is_deinterlaced(const Clip& clip) { return is_on(clip, &Processing::deinterlace); }
bool has_smooth_motion(const Clip& clip) { return is_on(clip, &Processing::smooth_motion); }
int isolate_voice_percent(const Clip& clip) {
  return percent(clip, &Processing::isolate_voice_percent);
}

bool has_picture_processing(const Clip& clip) {
  return stabilise_percent(clip) > 0 || picture_noise_percent(clip) > 0 || is_deinterlaced(clip) ||
         has_smooth_motion(clip);
}

void set_processing(Clip& clip, Processing wanted) {
  const bool any = wanted.stabilise_percent.value() || wanted.picture_noise_percent.value() ||
                   wanted.deinterlace.value() || wanted.smooth_motion.value() ||
                   wanted.isolate_voice_percent.value();
  clip.processing = any ? std::optional(std::move(wanted)) : std::optional<Processing>();
}

int smooth_factor(const Clip& clip, Rate source, int project_fps) {
  int speed = 100;  // the slowest; a freeze needs no more pictures
  for (const TimeLine& line : lines_of(clip)) {
    if (!line.jump && !line.stands_still()) {
      speed = std::min(speed, std::max(1, std::abs(line_speed(line))));
    }
  }
  if (speed >= 100 || source.num <= 0) return 1;
  // 59.94 pictures a second count as 60. In hundredths of a percent of the project's rate.
  const std::int64_t reached = source.num * speed * 100;
  const std::int64_t enough = std::int64_t{99} * project_fps * source.den * 100;
  return reached >= enough ? 1 : 2 * reached >= enough ? 2 : 4;
}

std::string recipe_of(const Clip& clip, MadeKind kind, const RecipeFacts& facts) {
  std::string recipe;
  const auto add = [&](const std::string& part) { recipe += (recipe.empty() ? "" : ";") + part; };
  if (kind == MadeKind::sound) {
    if (const int voice = isolate_voice_percent(clip)) add("voice=" + std::to_string(voice));
    return recipe;
  }
  if (kind == MadeKind::person && !has_person(clip)) return recipe;
  if (is_deinterlaced(clip)) add("deinterlace");
  if (const int noise = picture_noise_percent(clip)) add("noise=" + std::to_string(noise));
  if (const int calm = stabilise_percent(clip)) add("stabilise=" + std::to_string(calm));
  if (has_smooth_motion(clip) && facts.can_smooth_motion) {
    const int times = smooth_factor(clip, facts.source, facts.project_fps);
    if (times > 1) add("smooth=" + std::to_string(times));
  }
  if (kind == MadeKind::person) add("person=1");
  return recipe;
}

MadeRange made_range(const Clip& clip, Ms before_ms, Ms after_ms, Ms asset_duration_ms) {
  constexpr Ms kMore = 2000;
  constexpr Ms kStep = 10'000;
  const Ms from = std::max<Ms>(0, clip.source_in_ms - before_ms - kMore);
  const Ms to = clip.source_out_ms + after_ms + kMore;
  return {from / kStep * kStep, std::min((to + kStep - 1) / kStep * kStep, asset_duration_ms)};
}

}  // namespace editor
