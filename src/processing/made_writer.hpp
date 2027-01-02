// Writes the files of the cache: HEVC with a key frame every half second, or ALAC (plan 29 §4.2).
#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>

#include "media/pixel_buffer.hpp"

struct AVFrame;

namespace editor {

struct PictureFormat {
  int width = 0;
  int height = 0;
  /// About how many pictures a second.
  double rate = 30;
  /// Colour tags of FFmpeg, and the range, as in the original.
  int matrix = 2;
  int primaries = 2;
  int transfer = 2;
  bool full_range = false;
  bool deep = false;
  /// H.264 instead of HEVC, for outlines.
  bool h264 = false;
};
PictureFormat format_of(const AVFrame& frame, double rate);

/// Throws MediaError. The file is only complete after `finish`.
class PictureWriter {
 public:
  PictureWriter(const std::filesystem::path& path, const PictureFormat& format);
  ~PictureWriter();
  PictureWriter(const PictureWriter&) = delete;
  PictureWriter& operator=(const PictureWriter&) = delete;

  /// The next picture and its time in the file. HLG and PQ need the tags of `tag_colours`.
  void add(const PixelBuffer& picture, std::int64_t us);
  void finish();

 private:
  struct State;
  std::unique_ptr<State> state_;
};

/// The same for sound: stereo at 48 kHz, 24 bits.
class MadeSoundWriter {
 public:
  explicit MadeSoundWriter(const std::filesystem::path& path);
  ~MadeSoundWriter();
  MadeSoundWriter(const MadeSoundWriter&) = delete;
  MadeSoundWriter& operator=(const MadeSoundWriter&) = delete;

  /// Interleaved.
  void add(const float* samples, std::int64_t frames);
  void finish();

 private:
  struct State;
  std::unique_ptr<State> state_;
};

}  // namespace editor
