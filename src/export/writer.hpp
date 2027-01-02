// What every kind of output has in common: the same pictures and sound go in.
#pragma once

#include <cstdint>

namespace editor {

/// Throws MediaError. The file is only complete after `finish`.
class Writer {
 public:
  Writer() = default;
  virtual ~Writer() = default;
  Writer(const Writer&) = delete;
  Writer& operator=(const Writer&) = delete;

  /// The next picture: 4 bytes per pixel (red, green, blue, unused), rows from the top.
  virtual void add_picture(const std::uint8_t* rgba) = 0;
  /// The next samples, stereo at 48 kHz.
  virtual void add_sound(const float* samples, std::int64_t frames) = 0;
  virtual void finish() = 0;
};

}  // namespace editor
