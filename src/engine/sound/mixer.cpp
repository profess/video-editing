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

Mixer::Mixer(AudioPlan plan, std::map<std::string, std::filesystem::path> files, MadeByClip made)
    : plan_(std::move(plan)), files_(std::move(files)), made_(std::move(made)) {}

bool Mixer::open(Voice& voice, const std::filesystem::path& file, std::int64_t starts_at) {
  voice.file = file;
  voice.starts_at = starts_at;
  // Cuts often continue with the same file: then its reader only has to seek.
  if (const auto idle = idle_.find(file); idle != idle_.end()) {
    voice.reader = std::move(idle->second);
    idle_.erase(idle);
    return true;
  }
  try {
    voice.reader = std::make_unique<SoundReader>(file);
  } catch (const std::exception&) {
    return false;
  }
  return true;
}

Mixer::Voice& Mixer::voice_for(const AudioPlanEntry& entry) {
  const auto found = voices_.find(entry.clip_id);
  if (found != voices_.end()) return found->second;
  Voice voice;
  const auto made = made_.find(entry.clip_id);
  const bool opened = made != made_.end() && made->second.sound &&
                      open(voice, made->second.sound->path,
                           made->second.sound->starts_at_ms * (kSampleRate / 1000));
  if (const auto file = files_.find(entry.asset_id); !opened && file != files_.end()) {
    open(voice, file->second, 0);  // silent if that fails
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
        voice.reader->read(entry.source_start_sample + first - entry.start_sample - voice.starts_at,
                           block_.data(), last - first);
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
      if (voice.reader) idle_.emplace(voice.file, std::move(voice.reader));
      voices_.erase(entry.clip_id);
    }
  }
  std::for_each(out, out + frames * kChannels,
                [](float& sample) { sample = std::clamp(sample, -1.0F, 1.0F); });
}

SoundFeed mixed_sound(AudioPlan plan, std::map<std::string, std::filesystem::path> files,
                      MadeByClip made) {
  return [plan = std::move(plan), files = std::move(files), made = std::move(made)](
             std::int64_t from, const SoundSink& write) {
    constexpr std::int64_t kBlock = 2400;
    Mixer mixer(plan, files, made);
    std::vector<float> samples(static_cast<std::size_t>(kBlock * kChannels));
    for (std::int64_t at = from; at < mixer.total_samples(); at += kBlock) {
      mixer.render(at, samples.data(), kBlock);
      if (!write(samples.data(), kBlock)) return;
    }
  };
}

}  // namespace editor
