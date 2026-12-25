// Plays one file: pictures from a VideoSource, following the clock of a SoundOutput.
#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>

#include "engine/sound/sound_output.hpp"
#include "engine/video/frame_times.hpp"
#include "engine/video/video_source.hpp"
#include "media/media_file.hpp"

namespace editor {

/// Calls come from the UI thread, except `current`, which the drawing thread calls while the UI
/// thread waits.
class Player {
 public:
  /// `on_picture` is called on another thread when `current` may have changed while paused.
  /// Throws MediaError or std::runtime_error.
  Player(const std::filesystem::path& file, std::function<void()> on_picture);

  void play();
  void pause();
  /// Jumps, and keeps playing if it was.
  void seek(std::int64_t us);
  bool playing() const { return playing_; }
  std::int64_t position_us() const;

  /// The picture to draw now.
  VideoSource::Shown current();

  std::int64_t duration_us() const { return facts_.duration_ms * 1000; }
  /// Size as shown, after rotation.
  const MediaFacts& facts() const { return facts_; }
  Rate rate() const { return {facts_.fps_num, facts_.fps_den}; }
  const VideoSource& video() const { return video_; }
  SoundOutput& sound() { return sound_; }

 private:
  MediaFacts facts_;
  SoundOutput sound_;
  VideoSource video_;
  bool playing_ = false;
  std::int64_t paused_us_ = 0;
};

}  // namespace editor
