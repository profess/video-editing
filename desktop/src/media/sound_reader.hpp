// Reads the sound of a file from any point as 48 kHz stereo, for playback and export.
#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>

namespace editor {

/// Not thread-safe. Reading in order is quick; a jump costs a seek. Throws MediaError.
class SoundReader {
 public:
  static constexpr int kRate = 48'000;
  static constexpr int kChannels = 2;

  explicit SoundReader(const std::filesystem::path& path);
  ~SoundReader();
  SoundReader(const SoundReader&) = delete;
  SoundReader& operator=(const SoundReader&) = delete;

  /// Fills `out` with `frames` samples per channel, interleaved, from sample `from` of the file
  /// on. Where the file has no sound there is silence.
  void read(std::int64_t from, float* out, std::int64_t frames);

 private:
  struct State;
  std::unique_ptr<State> state_;
};

}  // namespace editor
