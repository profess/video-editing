#include "engine/sound/mixer.hpp"

#include <algorithm>
#include <exception>
#include <utility>

namespace editor {
namespace {

constexpr std::int64_t kChannels = SoundReader::kChannels;

/// `gain_at`, but an animated volume is only worked out a hundred times a second, with straight
/// lines between. This also softens jumps, which would click.
double heard_gain(const AudioPlanEntry& entry, std::int64_t at) {
  if (entry.volume.empty()) return gain_at(entry, at);
  constexpr std::int64_t kStep = kSampleRate / 100;
  const std::int64_t before = at / kStep * kStep;
  const std::int64_t after = std::min(before + kStep, entry.length_samples);
  const double from = gain_at(entry, before);
  return from + (gain_at(entry, after) - from) * static_cast<double>(at - before) /
                    static_cast<double>(after - before);
}

}  // namespace

Mixer::Mixer(AudioPlan plan, std::map<std::string, std::filesystem::path> files)
    : plan_(std::move(plan)), files_(std::move(files)) {}

Mixer::Voice& Mixer::voice_for(const AudioPlanEntry& entry) {
  const auto found = voices_.find(entry.clip_id);
  if (found != voices_.end()) return found->second;
  Voice voice{.asset_id = entry.asset_id, .reader = nullptr};
  // Cuts often continue with the same file: then its reader only has to seek.
  if (const auto idle = idle_.find(entry.asset_id); idle != idle_.end()) {
    voice.reader = std::move(idle->second);
    idle_.erase(idle);
  } else if (const auto file = files_.find(entry.asset_id); file != files_.end()) {
    try {
      voice.reader = std::make_unique<SoundReader>(file->second);
    } catch (const std::exception&) {  // NOLINT(bugprone-empty-catch)
      // Silent.
    }
  }
  return voices_.emplace(entry.clip_id, std::move(voice)).first->second;
}

void Mixer::render(std::int64_t from, float* out, std::int64_t frames) {
  std::fill(out, out + frames * kChannels, 0.0F);
  block_.resize(static_cast<std::size_t>(frames * kChannels));
  for (const AudioPlanEntry& entry : plan_.entries) {
    const std::int64_t first = std::max(from, entry.start_sample);
    const std::int64_t last = std::min(from + frames, entry.start_sample + entry.length_samples);
    if (first >= last) continue;
    Voice& voice = voice_for(entry);
    if (voice.reader) {
      try {
        voice.reader->read(entry.source_start_sample + first - entry.start_sample, block_.data(),
                           last - first);
        float* to = out + (first - from) * kChannels;
        const bool unchanged = is_unchanged(entry);
        for (std::int64_t i = 0; i < last - first; ++i) {
          const auto gain =
              unchanged ? 1.0F
                        : static_cast<float>(heard_gain(entry, first + i - entry.start_sample));
          for (std::int64_t c = 0; c < kChannels; ++c) {
            to[i * kChannels + c] += gain * block_[static_cast<std::size_t>(i * kChannels + c)];
          }
        }
      } catch (const std::exception&) {
        voice.reader.reset();  // damaged: silent from here on
      }
    }
    if (last == entry.start_sample + entry.length_samples) {
      if (voice.reader) idle_.emplace(entry.asset_id, std::move(voice.reader));
      voices_.erase(entry.clip_id);
    }
  }
  std::for_each(out, out + frames * kChannels,
                [](float& sample) { sample = std::clamp(sample, -1.0F, 1.0F); });
}

SoundFeed mixed_sound(AudioPlan plan, std::map<std::string, std::filesystem::path> files) {
  return [plan = std::move(plan), files = std::move(files)](std::int64_t from,
                                                            const SoundSink& write) {
    constexpr std::int64_t kBlock = 2400;
    Mixer mixer(plan, files);
    std::vector<float> samples(static_cast<std::size_t>(kBlock * kChannels));
    for (std::int64_t at = from; at < mixer.total_samples(); at += kBlock) {
      mixer.render(at, samples.data(), kBlock);
      if (!write(samples.data(), kBlock)) return;
    }
  };
}

}  // namespace editor
