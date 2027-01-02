// Which files a document needs made from its originals.
#pragma once

#include <filesystem>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "processing/made_files.hpp"

namespace editor {

struct NeededFile {
  std::string clip_id;
  std::string asset_id;
  MadeRequest request;
};

/// For every clip with a recipe, in order of the tracks; its picture, the outline of its persons,
/// then its sound. Not for what is neither seen nor heard: clips that are switched off, pictures on
/// hidden tracks, muted sound.
/// `files` by asset id; missing ones have no entry, and nothing is made from them.
std::vector<NeededFile> needed_files(const ProjectDocument& document,
                                     const std::vector<AssetInfo>& assets,
                                     const std::map<std::string, std::filesystem::path>& files,
                                     bool can_smooth_motion);

/// The persons of these clips are to be found in their originals, as if nothing were done to their
/// pictures: for an export with the originals, or if the picture could not be made.
void find_in_originals(std::vector<NeededFile>& needed, const std::set<std::string>& clip_ids);

/// Those of them that are there. An outline is only there together with the picture in which it was
/// found: without its made picture it is left out, and with an outline of the original the made
/// picture is.
MadeByClip find_made(const MadeCache& cache, const std::vector<NeededFile>& needed);

}  // namespace editor
