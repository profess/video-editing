// Files made from a clip's original, as the engine and the export get them (plan 29). `processing/`
// makes them.
#pragma once

#include <filesystem>
#include <map>
#include <optional>
#include <string>

#include "document/document.hpp"

namespace editor {

struct MadeFile {
  std::filesystem::path path;
  /// The original's time of its first picture or sample.
  Ms starts_at_ms = 0;
};

/// What takes the place of a clip's original.
struct MadeFiles {
  std::optional<MadeFile> picture;
  std::optional<MadeFile> sound;
};
/// By clip id. Clips without an entry use their original.
using MadeByClip = std::map<std::string, MadeFiles>;

}  // namespace editor
