#include "document/made_needs.hpp"

#include "document/generic.hpp"
#include "document/masks.hpp"
#include "document/properties.hpp"
#include "document/transitions.hpp"

namespace editor {
namespace {

/// The source time that clips[i] shows beyond one of its edges while clips[at] comes in.
Ms beyond(const std::vector<Clip>& clips, std::size_t i, std::size_t at, Ms min_ms) {
  const auto transition = active_transition(clips, at, min_ms);
  return transition ? transition->duration_ms * speed_percent(clips[i]) / 200 + 1 : 0;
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
        const MadeRange range = made_range(clip, beyond(*clips, i, i, min_ms),
                                           beyond(*clips, i, i + 1, min_ms), asset->duration_ms);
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
