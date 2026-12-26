// Reads a file's pictures in order, from any point. Decodes in hardware when the Mac can.
#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <vector>

#include "engine/video/picture.hpp"

namespace editor {

/// Not thread-safe, and every call can take a while. Throws MediaError.
class VideoDecoder {
 public:
  explicit VideoDecoder(const std::filesystem::path& path);
  ~VideoDecoder();
  VideoDecoder(const VideoDecoder&) = delete;
  VideoDecoder& operator=(const VideoDecoder&) = delete;

  /// Continues at the last key frame at or before `us`.
  void seek(std::int64_t us);
  /// The next picture in the order they are shown; null at the end of the file.
  std::optional<Picture> next();

  /// The last key frame at or before `us`, or null if the file has no list of them.
  std::optional<std::int64_t> key_frame_before(std::int64_t us) const;

  /// Degrees to turn the pictures clockwise.
  int rotation() const;
  bool in_hardware() const;

  /// The times of all pictures, sorted. Reads the whole file: for tests and measurements.
  static std::vector<std::int64_t> all_times(const std::filesystem::path& path);

 private:
  struct State;
  std::unique_ptr<State> state_;
};

}  // namespace editor
