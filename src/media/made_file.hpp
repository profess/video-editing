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
  /// Of an outline: there is no person in any picture.
  bool nobody = false;
};

/// What takes the place of a clip's original.
struct MadeFiles {
  std::optional<MadeFile> picture;
  std::optional<MadeFile> sound;
  /// The outline of the persons in the picture that is shown: white where somebody is, as large as
  /// the whole picture (plan 31). Belongs to `picture`, or to the original if that is absent.
  std::optional<MadeFile> person;
};
/// By clip id. Clips without an entry use their original.
using MadeByClip = std::map<std::string, MadeFiles>;

}  // namespace editor
