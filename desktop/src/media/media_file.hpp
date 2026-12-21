// Reading media files with FFmpeg's libraries, in-process.
#pragma once

#include <filesystem>
#include <functional>
#include <stdexcept>
#include <string>

#include "document/document.hpp"

struct AVFrame;

namespace editor {

/// The file can't be read or decoded. The message is for the user and never holds a path.
struct MediaError : std::runtime_error {
  using std::runtime_error::runtime_error;
};

/// What a file is. Without video, the picture facts are 0.
struct MediaFacts {
  Ms duration_ms = 0;
  int width = 0;  // as shown, with rotation applied
  int height = 0;
  int fps_num = 0;
  int fps_den = 0;
  bool has_audio = false;
  bool has_video = false;
};

MediaFacts probe(const std::filesystem::path& path);

enum class MediaKind { audio, video };

/// Gets each frame that leaves the filters. Returns whether to go on.
using FrameSink = std::function<bool(const AVFrame&)>;

/// Decodes the file's video or audio from `start_ms` on and runs it through `filters`, written as
/// for the `ffmpeg` tool. Times count from the file's own start. Pictures come upright. Returns
/// the end of the last decoded frame.
Ms run_filters(const std::filesystem::path& path, MediaKind kind, const std::string& filters,
               const FrameSink& sink, Ms start_ms = 0);

/// A metadata value that a filter left on the frame, or null.
const char* frame_metadata(const AVFrame& frame, const char* key);

/// Seconds to ms; halves round to even, as in the web app.
Ms seconds_to_ms(double seconds);

}  // namespace editor
