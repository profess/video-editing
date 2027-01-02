// The cache of files made from originals (plan 29 §4.2). They can be deleted at any time and are
// made again.
#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <string>

#include "document/processing.hpp"
#include "media/made_file.hpp"

namespace editor {

struct MadeRequest {
  std::filesystem::path original;
  std::string recipe;
  MadeKind kind = MadeKind::picture;
  MadeRange range;
};

/// An outline is found in the picture that is shown: the request for the made one, or null if that
/// is the original.
std::optional<MadeRequest> picture_of(const MadeRequest& outline);

/// Can be used on several threads at once, but only one may `make`.
class MadeCache {
 public:
  explicit MadeCache(std::filesystem::path folder);

  /// Also marks it as used now. Reads no media: null until the original is known.
  std::optional<MadeFile> find(const MadeRequest& request) const;
  /// What its file is called, without the time and the ending; null until the original is known.
  /// The same for the same content, also if the original was moved.
  std::optional<std::string> name(const MadeRequest& request) const;
  /// Reads the original's ends, so that `find` and `name` know it. Throws MediaError.
  void learn(const std::filesystem::path& original);

  /// Blocks. Writes to "<name>.part" and renames. False if stopped. Throws MediaError, also for an
  /// outline whose picture, see `picture_of`, isn't there yet.
  bool make(const MadeRequest& request, const std::function<bool(double)>& on_progress);

  /// Deletes the longest unused files until the folder holds at most this much; never those of
  /// `keep`.
  void trim(std::uintmax_t bytes, const std::set<std::filesystem::path>& keep);
  /// How much it holds now.
  std::uintmax_t size() const;

 private:
  /// Which content a path had when it was looked at.
  struct Original {
    std::uintmax_t size = 0;
    std::filesystem::file_time_type changed;
    std::string digest;
  };

  std::filesystem::path folder_;
  mutable std::mutex mutex_;  // for both maps
  std::map<std::filesystem::path, Original> originals_;
  std::map<std::string, MadeFile> made_;  // by name
};

}  // namespace editor
