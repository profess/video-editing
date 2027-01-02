#include "playback/audio_plan.hpp"

#include <algorithm>
#include <utility>

#include "document/animation.hpp"
#include "document/generic.hpp"
#include "document/properties.hpp"
#include "document/sound_effects.hpp"

namespace editor {

double gain_at(const AudioPlanEntry& entry, std::int64_t at) {
  const auto part = [](std::int64_t of, std::int64_t whole) {
    return whole == 0 ? 1.0 : std::min(1.0, static_cast<double>(of) / static_cast<double>(whole));
  };
  const double volume = entry.volume.empty()
                            ? 1
                            : value_at(entry.volume,
                                       (static_cast<double>(entry.source_start_sample) +
                                        static_cast<double>(at) * entry.rate) /
                                           (kSampleRate / 1000),
                                       clip_property("volume_percent").limits) /
                                  100;
  return entry.gain * volume * part(at, entry.fade_in_samples) *
         part(entry.length_samples - at, entry.fade_out_samples) *
         part(at, entry.crossfade_in_samples) *
         part(entry.length_samples - at, entry.crossfade_out_samples);
}

bool is_unchanged(const AudioPlanEntry& entry) {
  return entry.gain == 1 && entry.fade_in_samples == 0 && entry.fade_out_samples == 0 &&
         entry.crossfade_in_samples == 0 && entry.crossfade_out_samples == 0 &&
         entry.volume.empty() && entry.rate == 1 && entry.effects.empty() && entry.left == 1 &&
         entry.right == 1 && entry.channels.name() == "stereo";
}

namespace {

/// How loud the left and the right side are. The middle doesn't change anything.
std::pair<double, double> sides(int pan_percent) {
  const double pan = pan_percent / 100.0;
  return {std::min(1.0, 1 - pan), std::min(1.0, 1 + pan)};
}

/// Without those that do nothing.
std::vector<SoundEffect> effects_heard(const Clip& clip) {
  std::vector<SoundEffect> effects = sound_effects_of(clip);
  std::erase_if(effects, [](const SoundEffect& effect) { return does_nothing(effect); });
  return effects;
}

/// Whether the sound of `before` goes on in `clip`: a clip that was only split.
bool sounds_on(const Clip& before, const Clip& clip) {
  return end_ms(before) == clip.timeline_start_ms && before.asset_id == clip.asset_id &&
         before.source_out_ms == clip.source_in_ms &&
         speed_percent(before) == speed_percent(clip) && !is_silent(before) && !is_disabled(before);
}

}  // namespace

AudioPlan audio_plan(const ProjectDocument& document, const Facts& facts) {
  const int fps = fps_of(document);
  const auto sample = [&](Ms ms) { return divide(project_frame(ms, fps) * kSampleRate, fps); };
  /// Where the sound of clips[i] and of the clip before it are both heard.
  struct Overlap {
    std::int64_t start = 0;
    std::int64_t end = 0;
    std::int64_t length() const { return end - start; }
  };
  const Ms min_ms = min_duration_ms(document);
  const auto overlap = [&](const std::vector<Clip>& clips, std::size_t i) -> Overlap {
    const auto transition = active_transition(clips, i, min_ms);
    if (!transition || transition->type.name() != "crossfade") return {};
    const Ms half = transition->duration_ms / 2;
    return {sample(clips[i].timeline_start_ms - half), sample(clips[i].timeline_start_ms + half)};
  };
  AudioPlan plan{.total_samples = sample(duration_ms(document))};
  plan.master = master_volume_percent(document) / 100.0;
  for (const Track& track : document.tracks) {
    const int track_number = static_cast<int>(plan.tracks.size());
    const TrackSound mix = sound_of(track);
    const auto [track_left, track_right] = sides(mix.pan_percent);
    plan.tracks.push_back({.volume = mix.volume_percent / 100.0,
                           .left = track_left,
                           .right = track_right,
                           .ducked = 1 - mix.duck_percent / 100.0});
    track.visit([&](const auto& t) {
      if constexpr (requires { t.clips; }) {
        if (raw(t.muted)) return;
        const std::vector<Clip>& clips = raw(t.clips);
        std::int64_t row_start = 0;  // in the file, of the unbroken row that clips[i] is in
        for (std::size_t i = 0; i < clips.size(); ++i) {
          const Clip& clip = clips[i];
          if (!facts.at(clip.asset_id).has_audio || is_silent(clip) || is_disabled(clip)) continue;
          const std::vector<Keyframe>* volume = keyframes_of(clip, "volume_percent");
          const Fades fades = fades_of(clip);
          const Overlap in = overlap(clips, i);
          const Overlap out = overlap(clips, i + 1);
          const std::int64_t cut = sample(clip.timeline_start_ms);
          const std::int64_t start = in.length() > 0 ? in.start : cut;
          const std::int64_t end = out.length() > 0 ? out.end : sample(end_ms(clip));
          const std::int64_t source_start =
              clip.source_in_ms * (kSampleRate / 1000) - (cut - start);
          if (i == 0 || !sounds_on(clips[i - 1], clip)) row_start = source_start;
          const auto [left, right] = sides(pan_percent(clip));
          plan.entries.push_back({.clip_id = clip.id,
                                  .asset_id = clip.asset_id,
                                  .start_sample = start,
                                  .source_start_sample = source_start,
                                  .length_samples = end - start,
                                  .gain = volume_percent(clip) / 100.0,
                                  .fade_in_samples = fades.in * (kSampleRate / 1000),
                                  .fade_out_samples = fades.out * (kSampleRate / 1000),
                                  .crossfade_in_samples = in.length(),
                                  .crossfade_out_samples = out.length(),
                                  .volume = volume ? *volume : std::vector<Keyframe>(),
                                  .rate = speed_percent(clip) / 100.0,
                                  .effects = effects_heard(clip),
                                  .source_from_sample = row_start,
                                  .left = left,
                                  .right = right,
                                  .channels = channels_of(clip),
                                  .track = track_number});
        }
      }
    });
  }
  return plan;
}

}  // namespace editor
