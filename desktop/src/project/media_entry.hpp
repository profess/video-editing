// A media file of the project.
#pragma once

#include <cstdint>
#include <filesystem>

#include "document/timeline.hpp"

namespace editor {

struct MediaEntry {
  AssetInfo info;
  std::filesystem::path path;      // absolute, as last seen
  std::filesystem::path relative;  // from the project file's folder
  std::int64_t size_bytes = 0;
  std::int64_t modified_ns = 0;
  bool missing = false;  // found out when looking for the file; not stored
};

}  // namespace editor
