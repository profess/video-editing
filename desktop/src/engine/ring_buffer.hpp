// A queue of samples between one writing and one reading thread, without locks, so that the
// real-time audio thread can read from it (plans/12 D9).
#pragma once

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <vector>

namespace editor {

class RingBuffer {
 public:
  explicit RingBuffer(std::size_t capacity) : samples_(capacity) {}

  /// Writes as many as fit and returns how many.
  std::size_t write(const float* from, std::size_t count) {
    const std::size_t written = written_.load(std::memory_order_relaxed);
    const std::size_t used = written - read_.load(std::memory_order_acquire);
    count = std::min(count, samples_.size() - used);
    for (std::size_t i = 0; i < count; ++i) samples_[(written + i) % samples_.size()] = from[i];
    written_.store(written + count, std::memory_order_release);
    return count;
  }

  /// Reads as many as there are, up to `count`, and returns how many.
  std::size_t read(float* to, std::size_t count) {
    const std::size_t read = read_.load(std::memory_order_relaxed);
    count = std::min(count, written_.load(std::memory_order_acquire) - read);
    for (std::size_t i = 0; i < count; ++i) to[i] = samples_[(read + i) % samples_.size()];
    read_.store(read + count, std::memory_order_release);
    return count;
  }

  std::size_t size() const {
    return written_.load(std::memory_order_acquire) - read_.load(std::memory_order_acquire);
  }

  /// Only while neither thread is using it.
  void clear() {
    written_ = 0;
    read_ = 0;
  }

 private:
  std::vector<float> samples_;
  std::atomic<std::size_t> written_ = 0;
  std::atomic<std::size_t> read_ = 0;
};

}  // namespace editor
