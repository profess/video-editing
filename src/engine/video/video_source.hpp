// The pictures of one file, decoded on a thread of its own around the time that is wanted.
#pragma once

#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

#include "engine/video/picture_store.hpp"
#include "engine/video/video_decoder.hpp"

namespace editor {

class VideoSource {
 public:
  /// Keeps up to `max_pictures`. `on_picture` is called on the decoding thread for each new
  /// picture. Throws MediaError.
  VideoSource(const std::filesystem::path& path, std::size_t max_pictures,
              std::function<void()> on_picture);
  ~VideoSource();
  VideoSource(const VideoSource&) = delete;
  VideoSource& operator=(const VideoSource&) = delete;

  /// Asks for the pictures from `us` to `us + ahead_us`, or as many of them as fit. The newest
  /// request counts.
  void want(std::int64_t us, std::int64_t ahead_us);
  /// The same for playing backwards: the pictures from `us - behind_us` to `us`. As files can only
  /// be decoded forwards, it goes back in steps of `behind_us`, each from a key frame on, and
  /// begins with the next step as soon as one is used: a step can take many more pictures than it
  /// keeps. `behind_us` comes from `step_backwards`.
  void want_before(std::int64_t us, std::int64_t behind_us);
  /// How many pictures it keeps from now on.
  void set_max_pictures(std::size_t max_pictures);

  struct Shown {
    std::optional<Picture> picture;
    /// False while a closer one is still being decoded.
    bool exact = false;
  };
  /// The best picture there is right now for a time.
  Shown picture_at(std::int64_t us) const;

  int rotation() const { return rotation_; }
  bool in_hardware() const { return in_hardware_; }
  /// Why decoding stopped, or empty.
  std::string error() const;

 private:
  void work();
  void decode_towards(std::int64_t us);

  VideoDecoder decoder_;
  int rotation_;
  bool in_hardware_;
  std::function<void()> on_picture_;

  mutable std::mutex mutex_;  // for all until `position_`
  std::condition_variable wanted_changed_;
  PictureStore store_;
  std::int64_t want_us_ = 0;
  std::int64_t ahead_us_ = 0;
  /// Playing backwards: where the wanted pictures begin; they end at `want_us_`.
  std::optional<std::int64_t> from_us_;
  bool stop_ = false;
  std::string error_;

  // Only for the decoding thread.
  std::optional<std::int64_t> position_;  // time of the last decoded picture
  std::int64_t sought_us_ = -1;           // what the last seek was for

  std::thread thread_;
};

}  // namespace editor
