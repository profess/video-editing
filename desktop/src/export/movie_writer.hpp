// Writes an MP4: H.264 by the Mac's own encoder and AAC, tagged as BT.709.
#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>

namespace editor {

/// Throws MediaError. The file is only complete after `finish`.
class MovieWriter {
 public:
  struct Format {
    int width = 0;  // an odd size loses its last row or column
    int height = 0;
    int fps = 0;
    /// 1 to 100, for the encoder.
    int quality = 0;
  };

  MovieWriter(const std::filesystem::path& path, const Format& format);
  ~MovieWriter();
  MovieWriter(const MovieWriter&) = delete;
  MovieWriter& operator=(const MovieWriter&) = delete;

  /// The next picture: 4 bytes per pixel (red, green, blue, unused), rows from the top.
  void add_picture(const std::uint8_t* rgba);
  /// The next samples, stereo at 48 kHz.
  void add_sound(const float* samples, std::int64_t frames);
  void finish();

 private:
  struct State;
  std::unique_ptr<State> state_;
};

}  // namespace editor
