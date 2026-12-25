// Where the project's media files are: finding them again after they or the project were moved.
#pragma once

#include <filesystem>

#include "project/media_entry.hpp"

namespace editor {

std::filesystem::path absolute_path(const std::filesystem::path& path);

/// The path from the project file's folder to a media file.
std::filesystem::path relative_to_project(const std::filesystem::path& media,
                                          const std::filesystem::path& project);

/// Finds the media file: first next to the project, then where it was. A file of the recorded
/// size is preferred, because another file can have the same name.
void find_file(MediaEntry& entry, const std::filesystem::path& project);

/// Records that the entry's file is at `path`.
void set_file(MediaEntry& entry, const std::filesystem::path& path,
              const std::filesystem::path& project);

}  // namespace editor
