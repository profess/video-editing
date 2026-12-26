#include "project/media_files.hpp"

#include <sys/stat.h>

#include <optional>
#include <vector>

namespace editor {
namespace {

namespace fs = std::filesystem;

struct FileState {
  std::int64_t size_bytes = 0;
  std::int64_t modified_ns = 0;
};

/// Null if there is no such file.
std::optional<FileState> look_at(const fs::path& path) {
  struct stat info{};
  if (path.empty() || stat(path.c_str(), &info) != 0 || !S_ISREG(info.st_mode)) {
    return std::nullopt;
  }
  return FileState{info.st_size,
                   info.st_mtimespec.tv_sec * 1'000'000'000LL + info.st_mtimespec.tv_nsec};
}

}  // namespace

fs::path absolute_path(const fs::path& path) {
  std::error_code error;
  fs::path result = fs::weakly_canonical(path, error);
  return error ? fs::absolute(path).lexically_normal() : result;
}

void find_file(MediaEntry& entry, const fs::path& project) {
  const std::vector<fs::path> places = {
      entry.relative.empty() ? fs::path()
                             : (project.parent_path() / entry.relative).lexically_normal(),
      entry.path};
  for (const bool same_size : {true, false}) {
    for (const fs::path& place : places) {
      const auto state = look_at(place);
      if (!state || (same_size && state->size_bytes != entry.size_bytes)) continue;
      entry.path = place;
      entry.missing = false;
      return;
    }
  }
  entry.missing = true;
}

fs::path relative_to_project(const fs::path& media, const fs::path& project) {
  return media.lexically_relative(project.parent_path());
}

void set_file(MediaEntry& entry, const fs::path& path, const fs::path& project) {
  const FileState state = look_at(path).value_or(FileState());
  entry.path = path;
  entry.relative = relative_to_project(path, project);
  entry.size_bytes = state.size_bytes;
  entry.modified_ns = state.modified_ns;
  entry.missing = false;
}

}  // namespace editor
