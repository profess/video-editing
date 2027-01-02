// What an export makes (plan 26 §4.1). Not part of the project.
#pragma once

#include <optional>
#include <string>
#include <utility>

#include "document/processing.hpp"
#include "document/timeline.hpp"

namespace editor {

/// The defaults: the whole project as an MP4 in its own size.
struct ExportOptions {
  enum class Kind { movie, sound, picture, gif };
  enum class Codec { h264, hevc, prores };
  enum class Quality { small, normal, high };
  enum class SoundFormat { m4a, wav };
  enum class Captions { none, srt, vtt, in_file };
  Kind kind = Kind::movie;
  Codec codec = Codec::h264;
  Quality quality = Quality::normal;
  /// Of the shorter side in pixels; 0: as the project.
  int short_side = 0;
  /// Timeline ms, end exclusive; absent: everything. For a picture only the start counts.
  std::optional<std::pair<Ms, Ms>> range;
  SoundFormat sound = SoundFormat::m4a;
  Captions captions = Captions::none;
  /// Id of an overlay track.
  std::string caption_track;
  /// Leave it out of the picture.
  bool hide_caption_track = false;
};

struct Size {
  int width = 0;
  int height = 0;
  bool operator==(const Size&) const = default;
};
/// The project's shape, both sides even, at least 16.
Size output_size(const ProjectSettings& settings, int short_side);

/// Whether the encoder takes pictures of this size.
bool can_encode(const ExportOptions& options, Size size);

/// "mp4", "mov", "m4a", "wav", "png" or "gif".
std::string extension_of(const ExportOptions& options);

/// Frames of the project, end exclusive, limited to it. A picture is one frame.
struct FrameRange {
  std::int64_t first = 0;
  std::int64_t end = 0;
};
FrameRange frames_of(const ExportOptions& options, const ProjectDocument& document);

/// How long the output is.
Ms length_of(const ExportOptions& options, const ProjectDocument& document);

/// Whether the picture or the sound of this clip gets into the output, so that a file made from its
/// original is needed (plan 29).
bool uses_made(const ExportOptions& options, const ProjectDocument& document,
               const std::string& clip_id, MadeKind kind);

/// Throws std::runtime_error with a reason for the user.
void check_options(const ExportOptions& options, const ProjectDocument& document);

}  // namespace editor
