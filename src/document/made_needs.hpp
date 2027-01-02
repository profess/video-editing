// Which clips of a document need a file made from their original, and which part of it. The app
// makes them, the export checks that they are there.
#pragma once

#include <string>
#include <vector>

#include "document/processing.hpp"

namespace editor {

struct MadeNeed {
  const Clip* clip = nullptr;
  MadeKind kind = MadeKind::picture;
  std::string recipe;
  MadeRange range;
};

struct Beyond {
  Ms before = 0;
  Ms after = 0;
};
/// The source time that clips[i] shows outside of its range while it and the next clip come in.
Beyond beyond(const std::vector<Clip>& clips, std::size_t i, Ms min_duration_ms);

/// In order of the tracks; a clip's picture, then the outline of its persons, then its sound.
/// Leaves out what is neither seen nor heard: clips that are switched off, pictures on hidden
/// tracks, muted sound. Valid as long as the document.
std::vector<MadeNeed> made_needs(const ProjectDocument& document,
                                 const std::vector<AssetInfo>& assets, bool can_smooth_motion);

/// The clips that need smooth slow motion, in order, whether or not this Mac can make it.
std::vector<std::string> clips_with_smooth_motion(const ProjectDocument& document,
                                                  const std::vector<AssetInfo>& assets);

}  // namespace editor
