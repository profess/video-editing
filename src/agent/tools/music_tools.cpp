// The beats of the music on the timeline.
#include <algorithm>
#include <cmath>

#include "agent/tools/perception_common.hpp"
#include "agent/tools/perception_specs.hpp"
#include "document/properties.hpp"
#include "footage/music.hpp"
#include "footage/search.hpp"

namespace editor {
namespace {

using rfl::Description;
using rfl::Generic;
using Object = rfl::Generic::Object;
using Array = rfl::Generic::Array;

struct GetBeatsParams {
  Description<"Timeline start (ms). Default: 0.", std::optional<Time>> start_ms;
  Description<"Timeline end (ms). Default: the end of the project.", std::optional<Time>> end_ms;
  Description<
      "Give this to cut clips to the music: into how many clips the time from start_ms to end_ms "
      "is divided. Needs end_ms, the end of the finished video. The "
      "answer then has `parts` instead of all beats.",
      std::optional<IntBetween<1, 200>>>
      parts;
};

struct TimelineBeat {
  Ms at_ms = 0;
  int strength = 0;
  std::optional<double> loudness;
  std::optional<double> rise;
};

double one_decimal(double tenths) { return std::round(tenths) / 10; }

/// Why there are no beats for a clip, or null.
const char* missing_reason(const Track& track, const Clip& clip, const FootageLayers& layers) {
  if (is_disabled(clip)) return "switched off";
  if (is_muted(track) || is_muted(clip)) return "muted";
  if (is_pending(layers.beats)) return "not indexed yet";
  if (layers.beats->status == LayerStatus::skipped) return "not a music file";
  return layers.beats->ready() ? nullptr : "unknown: indexing failed";
}

/// The clip of the main track that starts at this moment, or null.
Generic clip_starting(const ProjectDocument& document, Ms at) {
  constexpr Ms kNear = 100;
  for (const Clip& clip : *clips_of(main_track(document))) {
    if (!is_disabled(clip) && std::abs(clip.timeline_start_ms - at) <= kNear) return clip.id;
  }
  return {};
}

/// Where the music gets much louder: the drop. Best first.
Array biggest_rises(const ProjectDocument& document, std::vector<TimelineBeat> beats) {
  constexpr std::size_t kMost = 3;
  constexpr double kSmallest = 30;  // tenths of LU
  constexpr Ms kApart = 5000;
  std::erase_if(beats, [&](const TimelineBeat& beat) { return beat.rise.value_or(0) < kSmallest; });
  std::ranges::stable_sort(beats, std::ranges::greater(),
                           [](const TimelineBeat& beat) { return *beat.rise; });
  std::vector<Ms> chosen;
  Array rises;
  for (const TimelineBeat& beat : beats) {
    if (chosen.size() == kMost) break;
    const auto near = [&](Ms other) { return std::abs(other - beat.at_ms) < kApart; };
    if (std::ranges::any_of(chosen, near)) continue;
    chosen.push_back(beat.at_ms);
    rises.push_back(object({{"at_ms", beat.at_ms},
                            {"rise", one_decimal(*beat.rise)},
                            {"starts_there", clip_starting(document, beat.at_ms)}}));
  }
  return rises;
}

/// Divides the time into parts of about the same length, with each cut on a beat.
Array divided(const std::vector<TimelineBeat>& beats, Ms start, Ms end, int count) {
  std::vector<Ms> edges = {start};
  for (int i = 1; i < count && !beats.empty(); ++i) {
    const Ms wanted = start + (end - start) * i / count;
    const Ms at = std::ranges::min_element(beats, {}, [&](const TimelineBeat& beat) {
                    return std::abs(beat.at_ms - wanted);
                  })->at_ms;
    if (at > edges.back() && at < end) edges.push_back(at);
  }
  edges.push_back(end);
  Array parts;
  for (std::size_t i = 1; i < edges.size(); ++i) {
    parts.push_back(object({{"start_ms", edges[i - 1]},
                            {"end_ms", edges[i]},
                            {"length_ms", edges[i] - edges[i - 1]}}));
  }
  return parts;
}

PerceptionResult get_beats(const ProjectDocument& document, const GetBeatsParams& p,
                           PerceptionContext& context) {
  constexpr std::size_t kMost = 400;
  const auto& from = p.start_ms.value();
  const auto& to = p.end_ms.value();
  const Ms start = from ? from->value() : 0;
  if (to && to->value() <= start) {
    throw OperationError("get_beats", "params_invalid", "end_ms must be greater than start_ms",
                         "end_ms");
  }
  if (p.parts.value() && !to) {
    // The project's end would often be that of the song, which is longer than the video.
    throw OperationError("get_beats", "params_invalid",
                         "with parts, end_ms is needed: how long the finished video should be",
                         "end_ms");
  }
  const auto inside = [&](Ms at) { return at >= start && (!to || at < to->value()); };

  Array clips;
  Array missing;
  std::vector<TimelineBeat> beats;
  for (const Track& track : document.tracks) {
    if (!is_audio(track)) continue;
    for (const Clip& clip : *clips_of(track)) {
      if (end_ms(clip) <= start || (to && clip.timeline_start_ms >= to->value())) continue;
      const FootageLayers& layers = layers_of(context.footage, clip.asset_id);
      if (const char* reason = missing_reason(track, clip, layers)) {
        missing.push_back(object({{"clip_id", clip.id}, {"reason", reason}}));
        continue;
      }
      const BeatsData& data = *ready(layers.beats);
      const LoudnessData* loudness = ready(layers.loudness);
      clips.push_back(object({{"clip_id", clip.id}, {"bpm", data.bpm}}));
      for (const Beat& beat : data.beats) {
        if (beat.at_ms < clip.source_in_ms || beat.at_ms >= clip.source_out_ms) continue;
        const Ms at = timeline_at(clip, beat.at_ms);
        if (!inside(at)) continue;
        beats.push_back({.at_ms = at, .strength = beat.strength});
        if (!loudness) continue;
        beats.back().loudness = loudness_around(*loudness, beat.at_ms);
        beats.back().rise = rise_at(*loudness, beat.at_ms);
      }
    }
  }
  std::ranges::stable_sort(beats, {}, &TimelineBeat::at_ms);

  Object data;
  data["clips"] = Generic(clips);
  data["biggest_rises"] = Generic(biggest_rises(document, beats));
  data["missing"] = Generic(missing);
  if (const auto& parts = p.parts.value()) {
    data["parts"] =
        Generic(beats.empty() ? Array() : divided(beats, start, to->value(), parts->value()));
    return {Generic(data), {}};
  }

  Array shown;
  for (const TimelineBeat& beat : beats) {
    if (shown.size() == kMost) break;
    shown.push_back(
        object({{"at_ms", beat.at_ms},
                {"strength", beat.strength},
                {"loudness", beat.loudness ? Generic(one_decimal(*beat.loudness)) : Generic()}}));
  }
  data["beats"] = Generic(shown);
  if (beats.size() > kMost) data["truncated_at_ms"] = Generic(beats[kMost].at_ms);
  return {Generic(data), {}};
}

}  // namespace

PerceptionTool get_beats_spec() {
  return tool<GetBeatsParams>(
      "get_beats",
      "The beats of the music on the audio tracks, in timeline times, to cut on. Each has its "
      "strength (0-100) and how loud the music is there (LUFS; higher is louder). biggest_rises "
      "are the beats where the music suddenly gets much louder, best first: the drop; starts_there "
      "is the id of the main track's clip that starts at that "
      "moment, or null. With parts, "
      "it says instead where to place that many clips so that every cut lies on a beat. Beats are "
      "only known for audio files.",
      get_beats);
}

}  // namespace editor
