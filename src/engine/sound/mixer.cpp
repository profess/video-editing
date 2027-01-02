#include "engine/sound/mixer.hpp"

#include <algorithm>
#include <cmath>
#include <deque>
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

/// Which channel of the file is heard on which side.
void route(const Channels& channels, float* samples, std::int64_t frames) {
  const std::string name = channels.name();
  if (name == "stereo") return;
  for (std::int64_t i = 0; i < frames; ++i) {
    float& left = samples[i * kChannels];
    float& right = samples[i * kChannels + 1];
    if (name == "left") {
      right = left;
    } else if (name == "right") {
      left = right;
    } else if (name == "mono") {
      left = right = (left + right) / 2;
    } else {
      std::swap(left, right);
    }
  }
}

/// Of a file that begins with the source's sample `starts_at`, from any sample of the source on;
/// silent before `least`.
void read_from(SoundReader& reader, std::int64_t starts_at, const Channels& channels,
               std::int64_t least, std::int64_t from, float* out, std::int64_t frames) {
  least = std::max(least, starts_at);
  const std::int64_t silent = std::clamp<std::int64_t>(least - from, 0, frames);
  std::fill_n(out, silent * kChannels, 0.0F);
  if (silent == frames) return;
  reader.read(from + silent - starts_at, out + silent * kChannels, frames - silent);
  route(channels, out + silent * kChannels, frames - silent);
}

/// Reads the source a second at a time and keeps the last three: a reader has to seek for
/// everything that isn't right after its last read, and a stretcher goes back again and again.
SoundSource in_blocks(SoundSource source) {
  struct Block {
    std::int64_t number;
    std::vector<float> samples;
  };
  constexpr std::int64_t kFrames = SoundReader::kRate;
  return [source = std::move(source), blocks = std::deque<Block>()](std::int64_t from, float* out,
                                                                    std::int64_t frames) mutable {
    for (std::int64_t at = from; at < from + frames;) {
      const std::int64_t number = at / kFrames;
      auto block = std::ranges::find(blocks, number, &Block::number);
      if (block == blocks.end()) {
        std::vector<float> samples(static_cast<std::size_t>(kFrames * kChannels));
        source(number * kFrames, samples.data(), kFrames);
        if (blocks.size() == 3) blocks.pop_front();
        blocks.push_back({number, std::move(samples)});
        block = blocks.end() - 1;
      }
      const std::int64_t offset = at - number * kFrames;
      const std::int64_t count = std::min(kFrames - offset, from + frames - at);
      std::copy_n(block->samples.begin() + offset * kChannels, count * kChannels,
                  out + (at - from) * kChannels);
      at += count;
    }
  };
}

// Ducking (plan 25 §4.5), in steps of 10 ms.
constexpr double kHeard = 0.01;  // -40 dBFS
constexpr std::int64_t kHold = 50;
constexpr double kDown = 1.0 / 15;  // the whole way in 150 ms
constexpr double kUp = 1.0 / 60;    // and back in 600 ms
/// After a jump: longer than waiting and going back up take together.
constexpr std::int64_t kRunIn = 150;

}  // namespace

SoundChain chain_of(const AudioPlanEntry& entry) {
  return chain_of(entry.effects, static_cast<int>(std::lround(entry.rate * 100)));
}

Mixer::Mixer(AudioPlan plan, std::map<std::string, std::filesystem::path> files, MadeByClip made)
    : plan_(std::move(plan)),
      files_(std::move(files)),
      made_(std::move(made)),
      ducks_(std::ranges::any_of(plan_.tracks,
                                 [](const TrackMix& track) { return track.ducked < 1; })),
      step_(static_cast<std::size_t>(kStep * kChannels)),
      limiter_(std::make_unique<SoundFilter>(
          SoundChain{.filters = "alimiter=limit=1:level=0:latency=1"}, 1,
          [this](std::int64_t from, float* out, std::int64_t frames) { sum(from, out, frames); })) {
}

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
  if (voice.reader) {
    // With points the source begins anywhere; the stretcher is silent before the clip.
    const bool limited = repeats_sound(entry.effects) && entry.lines.empty();
    const std::int64_t least = limited ? std::max<std::int64_t>(entry.source_from_sample, 0) : 0;
    SoundSource source = [reader = voice.reader.get(), least, starts_at = voice.starts_at,
                          channels = entry.channels](std::int64_t from, float* out,
                                                     std::int64_t frames) {
      read_from(*reader, starts_at, channels, least, from, out, frames);
    };
    if (!entry.lines.empty()) {
      voice.stretch = std::make_unique<LineStretch>(entry.lines, in_blocks(std::move(source)));
      source = [stretch = voice.stretch.get()](std::int64_t from, float* out, std::int64_t frames) {
        stretch->read(from, out, frames);
      };
    } else {
      source = [source = std::move(source), start = entry.source_start_sample](
                   std::int64_t from, float* out, std::int64_t frames) {
        source(start + from, out, frames);
      };
    }
    try {
      if (SoundChain chain = chain_of(entry); !chain.filters.empty()) {
        voice.filter =
            std::make_unique<SoundFilter>(std::move(chain), entry.rate, std::move(source));
      }
    } catch (const std::exception&) {
      voice.stretch.reset();
      voice.reader.reset();  // silent
    }
  }
  return voices_.emplace(entry.clip_id, std::move(voice)).first->second;
}

TrackMix Mixer::track_of(const AudioPlanEntry& entry) const {
  const auto track = static_cast<std::size_t>(entry.track);
  return track < plan_.tracks.size() ? plan_.tracks[track] : TrackMix{};
}

void Mixer::add_tracks(bool ducked, std::int64_t from, float* out, std::int64_t frames) {
  block_.resize(static_cast<std::size_t>(frames * kChannels));
  for (const AudioPlanEntry& entry : plan_.entries) {
    const std::int64_t first = std::max(from, entry.start_sample);
    const std::int64_t last = std::min(from + frames, entry.start_sample + entry.length_samples);
    if (first >= last) continue;
    const TrackMix track = track_of(entry);
    if ((track.ducked < 1) != ducked) continue;
    const Duck duck = ducked ? ducking_[static_cast<std::size_t>(entry.track)] : Duck{};
    Voice& voice = voice_for(entry);
    if (voice.reader) {
      try {
        const std::int64_t at = first - entry.start_sample;
        if (voice.filter) {
          voice.filter->read(at, block_.data(), last - first);
        } else if (voice.stretch) {
          voice.stretch->read(at, block_.data(), last - first);
        } else {
          read_from(*voice.reader, voice.starts_at, entry.channels, 0,
                    entry.source_start_sample + at, block_.data(), last - first);
        }
        float* to = out + (first - from) * kChannels;
        const bool unchanged = is_unchanged(entry);
        const double left = entry.left * track.volume * track.left;
        const double right = entry.right * track.volume * track.right;
        for (std::int64_t i = 0; i < last - first; ++i) {
          const double heard = unchanged ? 1 : heard_gain(entry, at + i);
          const double gain =
              heard * (duck.from + (duck.to - duck.from) * static_cast<double>(first - from + i) /
                                       static_cast<double>(frames));
          const float* sample = &block_[static_cast<std::size_t>(i * kChannels)];
          to[i * kChannels] += static_cast<float>(gain * left) * sample[0];
          to[i * kChannels + 1] += static_cast<float>(gain * right) * sample[1];
        }
      } catch (const std::exception&) {
        voice.filter.reset();
        voice.stretch.reset();
        voice.reader.reset();  // damaged: silent from here on
      }
    }
    if (last == entry.start_sample + entry.length_samples) {
      voice.filter.reset();
      voice.stretch.reset();
      if (voice.reader) idle_.emplace(voice.file, std::move(voice.reader));
      voices_.erase(entry.clip_id);
    }
  }
}

void Mixer::hear_key(std::int64_t number) {
  std::ranges::fill(step_, 0.0F);
  add_tracks(false, number * kStep, step_.data(), kStep);
  if (!ducks_) return;
  double power = 0;
  for (const float sample : step_) power += static_cast<double>(sample) * sample;
  if (std::sqrt(power / static_cast<double>(step_.size())) > kHeard) last_heard_ = number;
  const bool quiet = number - last_heard_ <= kHold;
  for (std::size_t i = 0; i < ducking_.size(); ++i) {
    Duck& duck = ducking_[i];
    duck.from = duck.to;
    duck.to = quiet ? std::max(plan_.tracks[i].ducked, duck.from - kDown)
                    : std::min(1.0, duck.from + kUp);
  }
}

void Mixer::make_step(std::int64_t number) {
  if (ducks_ && (!stepped_ || number != step_number_ + 1)) {
    ducking_.assign(plan_.tracks.size(), Duck{});
    last_heard_ = number - kRunIn - kHold - 1;
    for (std::int64_t before = number - kRunIn; before < number; ++before) hear_key(before);
  }
  hear_key(number);
  if (ducks_) add_tracks(true, number * kStep, step_.data(), kStep);
  step_number_ = number;
  stepped_ = true;
}

void Mixer::sum(std::int64_t from, float* out, std::int64_t frames) {
  for (std::int64_t done = 0; done < frames;) {
    const std::int64_t at = from + done;
    const std::int64_t number = at >= 0 ? at / kStep : -((-at + kStep - 1) / kStep);
    if (!stepped_ || number != step_number_) make_step(number);
    const std::int64_t inside = at - number * kStep;
    const std::int64_t count = std::min(kStep - inside, frames - done);
    for (std::int64_t i = 0; i < count * kChannels; ++i) {
      out[done * kChannels + i] = static_cast<float>(plan_.master) *
                                  step_[static_cast<std::size_t>(inside * kChannels + i)];
    }
    done += count;
  }
}

void Mixer::render(std::int64_t from, float* out, std::int64_t frames) {
  limiter_->read(from, out, frames);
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
