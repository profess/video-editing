// Passes sound through FFmpeg filters, from any place on. It hides that some filters are late and
// need time to settle, so playing and export sound the same.
#pragma once

#include <cstdint>
#include <functional>
#include <memory>

#include "engine/sound/sound_chain.hpp"

namespace editor {

/// Sound, 48 kHz stereo float, from any sample on. Silence outside.
using SoundSource = std::function<void(std::int64_t from, float* out, std::int64_t frames)>;

class SoundFilter {
 public:
  /// `rate`: source samples per sample that comes out; 2 at 200 % speed. Throws MediaError.
  SoundFilter(SoundChain chain, double rate, SoundSource source);
  ~SoundFilter();
  SoundFilter(const SoundFilter&) = delete;
  SoundFilter& operator=(const SoundFilter&) = delete;

  /// Quick in order. A jump builds the chain anew and lets it run in. It reads the source a little
  /// ahead. Throws MediaError.
  void read(std::int64_t from, float* out, std::int64_t frames);

 private:
  struct Graph;

  SoundChain chain_;
  double rate_;
  SoundSource source_;
  std::unique_ptr<Graph> graph_;
  /// The source sample that was fed first.
  std::int64_t start_ = 0;
  /// Where the next read goes on.
  std::int64_t next_ = 0;
  bool started_ = false;
};

}  // namespace editor
