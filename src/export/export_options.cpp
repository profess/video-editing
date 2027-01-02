#include "export/export_options.hpp"

#include <algorithm>
#include <stdexcept>

#include "document/generic.hpp"
#include "export/caption_file.hpp"
#include "playback/frames.hpp"

namespace editor {
namespace {

using Kind = ExportOptions::Kind;
using Codec = ExportOptions::Codec;
using Captions = ExportOptions::Captions;

constexpr int kLongestH264 = 4096;
constexpr int kLongest = 8192;
constexpr int kGifSeconds = 60;

void require(bool condition, const char* reason) {
  if (!condition) throw std::runtime_error(reason);
}

void check_captions(const ExportOptions& options, const ProjectDocument& document,
                    const FrameRange& frames) {
  const bool movie = options.kind == Kind::movie;
  if (options.captions == Captions::in_file) {
    require(movie && options.codec != Codec::prores, "Only MP4 videos can have captions inside.");
  } else {
    require(movie || options.kind == Kind::sound,
            "Captions can be saved only with a video or its sound.");
  }
  const Track* track = find_track(document, options.caption_track);
  const int fps = fps_of(document);
  require(track && is_overlay(*track) &&
              !cues_of(*track, frame_time(frames.first, fps), frame_time(frames.end, fps)).empty(),
          "There are no captions to export.");
}

}  // namespace

Size output_size(const ProjectSettings& settings, int short_side) {
  const int width = raw(settings.width);
  const int height = raw(settings.height);
  if (short_side == 0) return {width & ~1, height & ~1};
  const int shorter = std::min(width, height);
  const auto side = [&](std::int64_t length) {
    return std::max(16,
                    static_cast<int>(2 * divide(length * short_side, std::int64_t{2} * shorter)));
  };
  return {side(width), side(height)};
}

bool can_encode(const ExportOptions& options, Size size) {
  const bool h264 = options.kind == Kind::movie && options.codec == Codec::h264;
  return std::max(size.width, size.height) <= (h264 ? kLongestH264 : kLongest);
}

std::string extension_of(const ExportOptions& options) {
  switch (options.kind) {
    case Kind::sound:
      return options.sound == ExportOptions::SoundFormat::wav ? "wav" : "m4a";
    case Kind::picture:
      return "png";
    case Kind::gif:
      return "gif";
    case Kind::movie:
      break;
  }
  return options.codec == Codec::prores ? "mov" : "mp4";
}

FrameRange frames_of(const ExportOptions& options, const ProjectDocument& document) {
  const int fps = fps_of(document);
  const std::int64_t count = frame_count(document);
  FrameRange frames{.first = 0, .end = count};
  if (options.range) {
    frames.first = project_frame(std::max<Ms>(options.range->first, 0), fps);
    frames.end = std::min(project_frame(std::max<Ms>(options.range->second, 0), fps), count);
  }
  if (options.kind == Kind::picture) {
    // At the project's end the preview shows the last frame.
    frames.first = std::min(frames.first, std::max<std::int64_t>(count, 1) - 1);
    frames.end = frames.first + 1;
  }
  return frames;
}

Ms length_of(const ExportOptions& options, const ProjectDocument& document) {
  const FrameRange frames = frames_of(options, document);
  return frame_time(std::max<std::int64_t>(frames.end - frames.first, 0), fps_of(document));
}

bool uses_made(const ExportOptions& options, const ProjectDocument& document,
               const std::string& clip_id, MadeKind kind) {
  if (options.kind == Kind::sound && kind == MadeKind::picture) return false;
  if ((options.kind == Kind::picture || options.kind == Kind::gif) && kind == MadeKind::sound) {
    return false;
  }
  const FrameRange frames = frames_of(options, document);
  const int fps = fps_of(document);
  for (const Track& track : document.tracks) {
    const std::vector<Clip>* clips = clips_of(track);
    if (!clips) continue;
    const auto clip = std::ranges::find(*clips, clip_id, &Clip::id);
    if (clip == clips->end()) continue;
    // A transition also shows the clips beyond their edges, and the end of an echo sounds on.
    constexpr Ms kBeyond = 5000;
    return clip->timeline_start_ms - kBeyond < frame_time(frames.end, fps) &&
           end_ms(*clip) + kBeyond > frame_time(frames.first, fps);
  }
  return false;
}

void check_options(const ExportOptions& options, const ProjectDocument& document) {
  const std::int64_t count = frame_count(document);
  require(count > 0, "The project is empty.");
  const FrameRange frames = frames_of(options, document);
  require(frames.first < count, "This part begins after the end of the project.");
  require(frames.first < frames.end, "This part is shorter than one frame.");
  if (options.kind == Kind::gif) {
    require(frames.end - frames.first <= std::int64_t{kGifSeconds} * fps_of(document),
            "A GIF can be at most a minute long.");
  }
  if (options.kind != Kind::sound &&
      !can_encode(options, output_size(document.settings, options.short_side))) {
    throw std::runtime_error(options.kind == Kind::movie && options.codec == Codec::h264
                                 ? "H.264 can be at most 4096 pixels long. Choose a smaller size "
                                   "or HEVC."
                                 : "This size is too large. Choose a smaller one.");
  }
  if (options.captions != Captions::none) check_captions(options, document, frames);
}

}  // namespace editor
