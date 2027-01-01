// Pictures from files, read with macOS's ImageIO: our FFmpeg has no PNG decoder, and HEIC from a
// phone is a grid of tiles that it doesn't put together.
#pragma once

#include <filesystem>
#include <memory>
#include <optional>

struct __CVBuffer;

namespace editor {

/// The longest side that a still is read with for showing it.
inline constexpr int kStillLongest = 4096;

struct StillSize {
  int width = 0;  // upright
  int height = 0;
  /// The file has a channel for opacity. Every screenshot of macOS does, with all of it opaque.
  bool has_alpha = false;
};
/// Null if ImageIO doesn't know the file as a still picture. Reads only the head of the file.
std::optional<StillSize> still_size(const std::filesystem::path& path);

struct StillFacts {
  int width = 0;  // upright
  int height = 0;
  /// Of 1000 pixels, how many aren't opaque; rounded up, so 0 means every pixel is opaque.
  int transparent_permille = 0;
};
/// As `still_size`, but it also reads the pixels if the head names a channel for opacity. Throws
/// MediaError if it can't.
std::optional<StillFacts> probe_still(const std::filesystem::path& path);

/// 32BGRA, sRGB, colours multiplied by opacity, upright, at most `longest` pixels on the longer
/// side and never larger than the file. Throws MediaError.
std::shared_ptr<__CVBuffer> read_still(const std::filesystem::path& path, int longest);

}  // namespace editor
