// Pictures of the timeline.
#include <algorithm>
#include <cmath>
#include <optional>

#include "agent/tools/perception_common.hpp"
#include "agent/tools/perception_specs.hpp"
#include "document/properties.hpp"

namespace editor {
namespace {

using rfl::DefaultVal;
using rfl::Description;
using Object = rfl::Generic::Object;
using Array = rfl::Generic::Array;

constexpr Ms kEndRetry = 250;

// --- view_frames ---

struct ViewFramesParams {
  TrackId track_id;
  Start start_ms;
  End end_ms;
  using Count = Description<"Number of frames (1-8).", IntBetween<1, 8>>;
  DefaultVal<Count> count = Count(IntBetween<1, 8>(6));

  void check(const std::string& op) const {
    if (raw(end_ms) < raw(start_ms)) {
      throw OperationError(op, "params_invalid", "end_ms must not be before start_ms");
    }
  }
};

/// `count` times spread evenly from start to end, both included.
std::vector<Ms> sample_times(Ms start, Ms end, int count) {
  if (count == 1 || end == start) return {start};
  std::vector<Ms> times;
  times.reserve(static_cast<std::size_t>(count));
  for (int i = 0; i < count; ++i) {
    // nearbyint rounds halves to even, as Python's round does.
    times.push_back(start + static_cast<Ms>(std::nearbyint(static_cast<double>(i * (end - start)) /
                                                           (count - 1))));
  }
  return times;
}

/// The clip on screen at `at`; the project's last instant counts as its last frame.
const Clip* clip_at(const Track& track, Ms at, Ms project_end) {
  const Ms probe = at == project_end && at > 0 ? at - 1 : at;
  for (const Clip& clip : *clips_of(track)) {
    if (!is_disabled(clip) && clip.timeline_start_ms <= probe && probe < end_ms(clip)) return &clip;
  }
  return nullptr;
}

/// The very end of a file often has no decodable frame, so it is retried a little earlier.
std::optional<std::string> grab(FrameSource& frames, const Clip& clip, Ms source_ms) {
  for (const Ms at : {source_ms, std::max(clip.source_in_ms, source_ms - kEndRetry)}) {
    try {
      return frames.frame(clip.asset_id, at);
    } catch (const FrameUnavailable&) {
      continue;
    }
  }
  return std::nullopt;
}

PerceptionResult view_frames(const ProjectDocument& document, const ViewFramesParams& p,
                             PerceptionContext& context) {
  const std::string op = "view_frames";
  if (!context.frames) {
    throw OperationError(op, "frames_unavailable", "frames are not available here");
  }
  if (context.view_calls_left <= 0) {
    throw OperationError(op, "view_limit",
                         "no view_frames calls left in this request; decide from what you have");
  }
  const Ms start = raw(p.start_ms);
  const Ms end = raw(p.end_ms);
  const Ms project_end = duration_ms(document);
  if (end > project_end) {
    throw OperationError(
        op, "outside_timeline",
        "end_ms is after the end of the project (" + std::to_string(project_end) + " ms)",
        "end_ms");
  }
  const Track& track = inspect_track(document, op, p.track_id.value());
  --context.view_calls_left;

  const int count = raw(p.count);
  PerceptionResult result;
  Array frames;
  for (const Ms at : sample_times(start, end, count)) {
    const Clip* clip = clip_at(track, at, project_end);
    std::optional<std::string> jpeg;
    if (clip) {
      const Ms source = source_at(*clip, at);
      jpeg = grab(*context.frames, *clip, std::min(source, clip->source_out_ms - 1));
    }
    frames.push_back(object({{"at_ms", at},
                             {"kind", !clip  ? "gap"
                                      : jpeg ? "clip"
                                             : "unavailable"}}));
    if (jpeg) {
      result.images.push_back({"Frame at " + std::to_string(at) + " ms", std::move(*jpeg)});
    }
  }
  result.data = object(
      {{"frames", frames},
       {"spacing_ms", count > 1 ? (end - start) / (count - 1) : Ms{0}},
       {"calls_left", static_cast<std::int64_t>(context.view_calls_left)},
       {"note", result.images.empty() ? "no images: every sampled time is a gap or unavailable"
                                      : "the images follow in the next message"}});
  return result;
}

}  // namespace

PerceptionTool view_frames_spec() {
  return tool<ViewFramesParams>(
      "view_frames",
      "Look at the video: returns `count` frames evenly spaced from start_ms to end_ms (both "
      "included), as images labeled with their timeline time. Use it to check what is on "
      "screen and to find the exact moment of a visual event: look at a wide range first, "
      "then narrow it down. Frames show the source video without the project's text overlays.",
      view_frames, true);
}

}  // namespace editor
