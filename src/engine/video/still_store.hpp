// The pictures of a project's stills, read from their files on a thread of its own.
#pragma once

#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

#include "engine/video/picture.hpp"

namespace editor {

class StillStore {
 public:
  /// `on_change` is called on another thread when a picture is there or can't be read.
  explicit StillStore(std::function<void()> on_change);
  ~StillStore();
  StillStore(const StillStore&) = delete;
  StillStore& operator=(const StillStore&) = delete;

  /// The picture of an asset, which counts as used now. Empty until it is read, which the first
  /// call for a path begins.
  std::optional<Picture> get(const std::string& asset_id, const std::filesystem::path& path);
  /// Why it can't be read, or empty.
  std::string error(const std::string& asset_id) const;
  /// Keeps what was used since the last call, and the four others used most recently. One can take
  /// 64 MB.
  void trim();

 private:
  struct Slot {
    std::filesystem::path path;
    std::optional<Picture> picture;
    std::string error;
    std::uint64_t used = 0;  // when, as a count of calls
  };
  void work();

  std::function<void()> on_change_;
  mutable std::mutex mutex_;
  std::condition_variable wanted_;
  std::map<std::string, Slot> slots_;  // by asset id
  std::uint64_t clock_ = 0;
  std::uint64_t trimmed_ = 0;
  bool stop_ = false;
  std::thread thread_;
};

}  // namespace editor
