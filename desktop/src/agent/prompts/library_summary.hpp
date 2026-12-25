// One line per file of the project about what is in it, for the system prompt (plan 14 §4.2).
//
//   - clip_2.mp4 (asset 3f…): speech: none. 4 shots, for example: "…"; "…"; "…"
#pragma once

#include <string>
#include <vector>

#include "document/timeline.hpp"
#include "footage/footage.hpp"

namespace editor {

/// At most 4000 characters: files that don't fit are only counted. Times are source times.
std::string library_summary(const std::vector<AssetInfo>& assets, const FootageIndexes& indexes);

}  // namespace editor
