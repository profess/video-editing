#include "document/made_needs.hpp"

#include <algorithm>
#include <cstdlib>

#include "document/generic.hpp"
#include "document/masks.hpp"
#include "document/properties.hpp"
#include "document/time_map.hpp"
#include "document/transitions.hpp"

namespace editor {
namespace {

struct Beyond {
  Ms before = 0;
  Ms after = 0;
};
/// The source time that clips[i] shows outside of its range while it and the next clip come in.
Beyond beyond(const std::vector<Clip>& clips, std::size_t i, Ms min_ms) {
  Ms speed = 1;  // the fastest
  for (const TimeLine& line : lines_of(clips[i])) {
    if (!line.jump) speed = std::max<Ms>(speed, std::abs(line_speed(line)));
  }
  const auto shown = [&](std::size_t at) -> Ms {
    const auto transition = active_transition(clips, at, min_ms);
    return transition ? transition->duration_ms * speed / 200 + 1 : 0;
  };
  const Beyond result{shown(i), shown(i + 1)};
  // With points either edge can show either side of the file.
  const Ms most = std::max(result.before, result.after);
  return has_time_map(clips[i]) ? Beyond{most, most} : result;
}

}  // namespace

std::vector<MadeNeed> made_needs(const ProjectDocument& document,
                                 const std::vector<AssetInfo>& assets, bool can_smooth_motion) {
  std::vector<MadeNeed> needs;
  const Ms min_ms = min_duration_ms(document);
  for (const Track& track : document.tracks) {
    const std::vector<Clip>* clips = clips_of(track);
    if (!clips) continue;
    const bool seen = track.visit([](const auto& t) {
      if constexpr (requires { t.hidden; }) return !raw(t.hidden);
      return false;
    });
    for (std::size_t i = 0; i < clips->size(); ++i) {
      const Clip& clip = (*clips)[i];
      if (is_disabled(clip) || (!clip.processing.value() && !has_person(clip))) continue;
      const AssetInfo* asset = find_asset(assets, clip.asset_id);
      if (!asset) continue;
      const RecipeFacts facts{.source = {asset->fps_num, asset->fps_den},
                              .project_fps = static_cast<int>(raw(document.settings.fps)),
                              .can_smooth_motion = can_smooth_motion};
      const auto add = [&](MadeKind kind) {
        std::string recipe = recipe_of(clip, kind, facts);
        if (recipe.empty()) return;
        const Beyond more = beyond(*clips, i, min_ms);
        const MadeRange range = made_range(clip, more.before, more.after, asset->duration_ms);
        needs.push_back({&clip, kind, std::move(recipe), range});
      };
      if (seen && is_video(track)) {
        add(MadeKind::picture);
        if (!asset->is_still) add(MadeKind::person);
      }
      if (!is_muted(track) && !is_silent(clip) && asset->has_audio) add(MadeKind::sound);
    }
  }
  return needs;
}

std::vector<std::string> clips_with_smooth_motion(const ProjectDocument& document,
                                                  const std::vector<AssetInfo>& assets) {
  std::vector<std::string> ids;
  for (const MadeNeed& need : made_needs(document, assets, true)) {
    if (need.kind == MadeKind::picture && need.recipe.find("smooth=") != std::string::npos)
      ids.push_back(need.clip->id);
  }
  return ids;
}

}  // namespace editor
