// The decoders of the clips around the playhead. Opens and closes files on a thread of its own,
// since both can take a while.
#pragma once

#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include "engine/video/video_source.hpp"

namespace editor {

/// Which decoder shows a layer. The rounds of a loop take turns with two, so that the next one is
/// ready when it begins.
std::string decoder_id(const std::string& clip_id, int round);

/// How many pictures of this size a clip may keep: about 150 MB, but at least 8.
std::size_t pictures_for(int width, int height);
/// The same for a clip that runs backwards: about 500 MB, from 40 to 128. Each step back begins at
/// a key frame, so large steps decode much less in vain.
std::size_t pictures_backwards(int width, int height);

class SourcePool {
 public:
  /// `on_change` is called on other threads when a file is open or has a new picture.
  explicit SourcePool(std::function<void()> on_change);
  ~SourcePool();
  SourcePool(const SourcePool&) = delete;
  SourcePool& operator=(const SourcePool&) = delete;

  struct Entry {
    /// Null until the file is open.
    std::shared_ptr<VideoSource> source;
    /// Why it can't be opened, or empty.
    std::string error;
  };
  /// The clip's decoder. The first call for a clip begins to open it. Another `max_pictures` counts
  /// for an open file too.
  Entry get(const std::string& clip_id, const std::filesystem::path& file,
            std::size_t max_pictures);

  /// Closes the least recently used ones beyond six, but none of these.
  void trim(const std::set<std::string>& in_use);

 private:
  struct Slot {
    std::filesystem::path file;
    std::size_t max_pictures = 0;
    Entry entry;
    std::uint64_t used = 0;  // when, as a count of calls
  };
  void work();

  std::function<void()> on_change_;
  std::mutex mutex_;
  std::condition_variable work_changed_;
  std::map<std::string, Slot> slots_;
  std::vector<std::shared_ptr<VideoSource>> to_close_;
  std::uint64_t clock_ = 0;
  bool stop_ = false;
  std::thread thread_;
};

}  // namespace editor
