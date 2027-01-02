#include "processing/needed_files.hpp"

#include <algorithm>

#include "document/made_needs.hpp"

namespace editor {

std::vector<NeededFile> needed_files(const ProjectDocument& document,
                                     const std::vector<AssetInfo>& assets,
                                     const std::map<std::string, std::filesystem::path>& files,
                                     bool can_smooth_motion) {
  std::vector<NeededFile> needed;
  for (MadeNeed& need : made_needs(document, assets, can_smooth_motion)) {
    const auto file = files.find(need.clip->asset_id);
    if (file == files.end()) continue;
    needed.push_back({need.clip->id,
                      need.clip->asset_id,
                      {file->second, std::move(need.recipe), need.kind, need.range}});
  }
  return needed;
}

void find_in_originals(std::vector<NeededFile>& needed, const std::set<std::string>& clip_ids) {
  for (NeededFile& file : needed) {
    if (file.request.kind == MadeKind::person && clip_ids.contains(file.clip_id)) {
      file.request.recipe = "person=1";
    }
  }
}

MadeByClip find_made(const MadeCache& cache, const std::vector<NeededFile>& needed) {
  MadeByClip made;
  for (const NeededFile& file : needed) {
    auto found = cache.find(file.request);
    if (!found) continue;
    if (file.request.kind == MadeKind::sound) {
      made[file.clip_id].sound = std::move(found);
    } else if (file.request.kind == MadeKind::picture) {
      const auto outline = std::ranges::find_if(needed, [&](const NeededFile& other) {
        return other.clip_id == file.clip_id && other.request.kind == MadeKind::person;
      });
      if (outline == needed.end() || picture_of(outline->request)) {
        made[file.clip_id].picture = std::move(found);
      }
    } else {
      const auto picture = picture_of(file.request);
      if (!picture || cache.find(*picture)) made[file.clip_id].person = std::move(found);
    }
  }
  return made;
}

}  // namespace editor
