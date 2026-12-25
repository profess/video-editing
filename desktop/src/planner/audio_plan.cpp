#include "planner/audio_plan.hpp"

#include "operations/support/params.hpp"

namespace editor {

AudioPlan audio_plan(const ProjectDocument& document, const Facts& facts) {
  const int fps = fps_of(document);
  const auto sample = [&](Ms ms) { return divide(project_frame(ms, fps) * kSampleRate, fps); };
  AudioPlan plan{.total_samples = sample(duration_ms(document))};
  for (const Track& track : document.tracks) {
    track.visit([&](const auto& t) {
      if constexpr (requires { t.clips; }) {
        if (raw(t.muted)) return;
        for (const Clip& clip : raw(t.clips)) {
          if (!facts.at(clip.asset_id).has_audio) continue;
          const std::int64_t start = sample(clip.timeline_start_ms);
          plan.entries.push_back({.clip_id = clip.id,
                                  .asset_id = clip.asset_id,
                                  .start_sample = start,
                                  .source_start_sample = clip.source_in_ms * (kSampleRate / 1000),
                                  .length_samples = sample(end_ms(clip)) - start});
        }
      }
    });
  }
  return plan;
}

}  // namespace editor
