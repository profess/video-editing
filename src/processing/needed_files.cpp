#include "processing/needed_files.hpp"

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

MadeByClip find_made(const MadeCache& cache, const std::vector<NeededFile>& needed) {
  MadeByClip made;
  for (const NeededFile& file : needed) {
    if (auto found = cache.find(file.request)) {
      MadeFiles& files = made[file.clip_id];
      (file.request.kind == MadeKind::sound ? files.sound : files.picture) = std::move(found);
    }
  }
  return made;
}

}  // namespace editor
