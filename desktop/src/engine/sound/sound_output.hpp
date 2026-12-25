// Plays sound, and is the clock that the pictures follow (plan 13 §2.4).
#pragma once

#include <AudioToolbox/AudioToolbox.h>

#include <atomic>
#include <cstdint>
#include <functional>
#include <thread>
#include <vector>

#include "engine/sound/ring_buffer.hpp"

namespace editor {

/// Takes stereo samples at 48 kHz. Returns false when no more are wanted.
using SoundSink = std::function<bool(const float* samples, std::int64_t frames)>;
/// Hands the sound from sample `from` on to `write`, until that returns false or the sound ends.
/// Runs on a thread of its own.
using SoundFeed = std::function<void(std::int64_t from, const SoundSink& write)>;

/// All calls from one thread, except `position_us`. Throws std::runtime_error.
class SoundOutput {
 public:
  /// Without a feed, and after its end, it plays silence, so that there is always a clock.
  explicit SoundOutput(SoundFeed feed = nullptr);
  ~SoundOutput();
  SoundOutput(const SoundOutput&) = delete;
  SoundOutput& operator=(const SoundOutput&) = delete;

  /// Only while stopped.
  void set_feed(SoundFeed feed);
  /// Plays from `us` on. Returns when sound is about to come out.
  void start(std::int64_t us);
  void stop();

  /// The time that is heard right now. After `stop`, where it stopped.
  std::int64_t position_us() const;

  /// For measuring: remembers when loud sounds after silence would be heard, and plays silence
  /// instead of them. Before `start`.
  void watch_clicks();
  /// When they were heard, in seconds of the host clock. After `stop`.
  std::vector<double> clicks() const;

  /// Seconds of the host clock.
  static double now();

 private:
  static OSStatus render(void* self, AudioUnitRenderActionFlags* flags, const AudioTimeStamp* time,
                         UInt32 bus, UInt32 frames, AudioBufferList* buffers);
  void fill(float* samples, std::uint32_t frames, double heard_at);
  /// Fills the ring buffer: the feed's sound, then silence.
  void mix(std::int64_t from_us);
  /// Waits for room. False when stopping.
  bool write(const float* samples, std::size_t count);

  SoundFeed feed_;
  AudioUnit unit_ = nullptr;
  double latency_ = 0;  // from the time Core Audio names until the speaker, in seconds
  RingBuffer ring_;
  std::thread mixer_;
  std::atomic<bool> stopping_ = false;
  bool running_ = false;

  std::int64_t start_us_ = 0;
  std::int64_t stopped_us_ = 0;
  // Written by the audio thread: `played_` frames had been handed over when the buffer began that
  // is heard at `heard_at_` and holds `length_` frames. An odd `version_` means mid-change.
  std::atomic<std::uint32_t> version_ = 0;
  std::atomic<std::int64_t> played_ = 0;
  std::atomic<std::int64_t> length_ = 0;
  std::atomic<double> heard_at_ = 0;

  // For measuring, only touched by the audio thread while it runs.
  std::vector<double> clicks_;
  std::size_t click_count_ = 0;
  std::int64_t quiet_frames_ = 0;
};

}  // namespace editor
