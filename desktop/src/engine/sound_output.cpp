#include "engine/sound_output.hpp"

#include <CoreAudio/CoreAudio.h>
#include <mach/mach_time.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <stdexcept>

#include "media/media_file.hpp"

extern "C" {
#include <libavutil/frame.h>
}

namespace editor {
namespace {

constexpr int kRate = 48'000;
constexpr int kChannels = 2;
constexpr std::size_t kBufferedFrames = kRate / 2;
constexpr std::int64_t kMicrosPerSecond = 1'000'000;

void require(OSStatus status) {
  if (status != noErr) {
    throw std::runtime_error("cannot use the sound output (" + std::to_string(status) + ")");
  }
}

double seconds(std::uint64_t host_time) {
  static const double tick = [] {
    mach_timebase_info_data_t info;
    mach_timebase_info(&info);
    return static_cast<double>(info.numer) / info.denom / 1e9;
  }();
  return static_cast<double>(host_time) * tick;
}

UInt32 device_frames(AudioObjectID device, AudioObjectPropertySelector property) {
  const AudioObjectPropertyAddress address{property, kAudioObjectPropertyScopeOutput,
                                           kAudioObjectPropertyElementMain};
  UInt32 frames = 0;
  UInt32 size = sizeof frames;
  const OSStatus status = AudioObjectGetPropertyData(device, &address, 0, nullptr, &size, &frames);
  return status == noErr ? frames : 0;
}

/// Seconds that the output device adds after the time Core Audio gives for a buffer.
double device_latency(AudioUnit unit) {
  AudioObjectID device = 0;
  UInt32 size = sizeof device;
  if (AudioUnitGetProperty(unit, kAudioOutputUnitProperty_CurrentDevice, kAudioUnitScope_Global, 0,
                           &device, &size) != noErr) {
    return 0;
  }
  UInt32 frames = device_frames(device, kAudioDevicePropertyLatency);
  const AudioObjectPropertyAddress streams{kAudioDevicePropertyStreams,
                                           kAudioObjectPropertyScopeOutput,
                                           kAudioObjectPropertyElementMain};
  AudioObjectID stream = 0;
  size = sizeof stream;
  if (AudioObjectGetPropertyData(device, &streams, 0, nullptr, &size, &stream) == noErr) {
    frames += device_frames(stream, kAudioStreamPropertyLatency);
  }
  const AudioObjectPropertyAddress rate_address{kAudioDevicePropertyNominalSampleRate,
                                                kAudioObjectPropertyScopeOutput,
                                                kAudioObjectPropertyElementMain};
  Float64 rate = kRate;
  size = sizeof rate;
  AudioObjectGetPropertyData(device, &rate_address, 0, nullptr, &size, &rate);
  return frames / rate;
}

}  // namespace

double SoundOutput::now() { return seconds(mach_absolute_time()); }

SoundOutput::SoundOutput(std::optional<std::filesystem::path> file)
    : file_(std::move(file)), ring_(kBufferedFrames * kChannels) {
  const AudioComponentDescription description{.componentType = kAudioUnitType_Output,
                                              .componentSubType = kAudioUnitSubType_DefaultOutput,
                                              .componentManufacturer = kAudioUnitManufacturer_Apple,
                                              .componentFlags = 0,
                                              .componentFlagsMask = 0};
  AudioComponent component = AudioComponentFindNext(nullptr, &description);
  if (!component) throw std::runtime_error("there is no sound output");
  require(AudioComponentInstanceNew(component, &unit_));
  const AudioStreamBasicDescription format{
      .mSampleRate = kRate,
      .mFormatID = kAudioFormatLinearPCM,
      .mFormatFlags = static_cast<AudioFormatFlags>(kAudioFormatFlagsNativeFloatPacked),
      .mBytesPerPacket = sizeof(float) * kChannels,
      .mFramesPerPacket = 1,
      .mBytesPerFrame = sizeof(float) * kChannels,
      .mChannelsPerFrame = kChannels,
      .mBitsPerChannel = 8 * sizeof(float),
      .mReserved = 0};
  const AURenderCallbackStruct callback{render, this};
  try {
    require(AudioUnitSetProperty(unit_, kAudioUnitProperty_StreamFormat, kAudioUnitScope_Input, 0,
                                 &format, sizeof format));
    require(AudioUnitSetProperty(unit_, kAudioUnitProperty_SetRenderCallback, kAudioUnitScope_Input,
                                 0, &callback, sizeof callback));
    require(AudioUnitInitialize(unit_));
  } catch (...) {
    AudioComponentInstanceDispose(unit_);
    throw;
  }
  latency_ = device_latency(unit_);
}

SoundOutput::~SoundOutput() {
  stop();
  AudioUnitUninitialize(unit_);
  AudioComponentInstanceDispose(unit_);
}

void SoundOutput::start(std::int64_t us) {
  stop();
  ring_.clear();
  start_us_ = us;
  played_ = 0;
  length_ = 0;
  heard_at_ = 0;
  click_count_ = 0;
  quiet_frames_ = 0;
  stopping_ = false;
  mixer_ = std::thread([this, us] { mix(us); });
  // A head start for the mixer, so that the first buffers aren't empty.
  while (ring_.size() < kBufferedFrames * kChannels / 4) {
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
  require(AudioOutputUnitStart(unit_));
  running_ = true;
}

void SoundOutput::stop() {
  if (running_) {
    stopped_us_ = position_us();
    AudioOutputUnitStop(unit_);
    running_ = false;
  }
  stopping_ = true;
  if (mixer_.joinable()) mixer_.join();
}

std::int64_t SoundOutput::position_us() const {
  if (!running_) return stopped_us_;
  std::int64_t played = 0;
  std::int64_t length = 0;
  double heard_at = 0;
  std::uint32_t version = 0;
  do {
    version = version_.load();
    played = played_.load();
    length = length_.load();
    heard_at = heard_at_.load();
  } while (version % 2 != 0 || version != version_.load());
  if (length == 0) return start_us_;
  // Buffers are named ahead of time, so this usually lies before the current one. It never runs
  // past what has been handed over: without sound the clock stands still.
  const double frames = static_cast<double>(played) + (now() - heard_at) * kRate;
  const double heard = std::clamp(frames, 0.0, static_cast<double>(played + length));
  return start_us_ + static_cast<std::int64_t>(heard / kRate * kMicrosPerSecond);
}

OSStatus SoundOutput::render(void* self, AudioUnitRenderActionFlags* /*flags*/,
                             const AudioTimeStamp* time, UInt32 /*bus*/, UInt32 frames,
                             AudioBufferList* buffers) {
  auto* output = static_cast<SoundOutput*>(self);
  output->fill(static_cast<float*>(buffers->mBuffers[0].mData), frames,
               seconds(time->mHostTime) + output->latency_);
  return noErr;
}

void SoundOutput::fill(float* samples, std::uint32_t frames, double heard_at) {
  const std::size_t wanted = static_cast<std::size_t>(frames) * kChannels;
  const std::size_t got = ring_.read(samples, wanted);
  std::fill(samples + got, samples + wanted, 0.0F);
  const auto got_frames = static_cast<std::int64_t>(got / kChannels);
  if (got_frames > 0) {
    ++version_;
    played_ = played_ + length_;
    length_ = got_frames;
    heard_at_ = heard_at;
    ++version_;
  }
  if (clicks_.empty()) return;
  for (std::uint32_t i = 0; i < frames; ++i) {
    if (std::abs(samples[static_cast<std::size_t>(i) * kChannels]) < 0.1F) {
      ++quiet_frames_;
      continue;
    }
    if (quiet_frames_ > kRate / 4 && click_count_ < clicks_.size()) {
      clicks_[click_count_++] = heard_at + static_cast<double>(i) / kRate;
    }
    quiet_frames_ = 0;
  }
  std::fill(samples, samples + wanted, 0.0F);
}

void SoundOutput::watch_clicks() { clicks_.assign(1000, 0); }

std::vector<double> SoundOutput::clicks() const {
  return {clicks_.begin(), clicks_.begin() + static_cast<std::ptrdiff_t>(click_count_)};
}

bool SoundOutput::write(const float* samples, std::size_t count) {
  while (count > 0) {
    if (stopping_) return false;
    const std::size_t written = ring_.write(samples, count);
    samples += written;
    count -= written;
    if (count > 0) std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
  return !stopping_;
}

void SoundOutput::mix(std::int64_t from_us) {
  static constexpr std::array<float, std::size_t{4800} * kChannels> kSilence{};
  const std::int64_t from = from_us * kRate / kMicrosPerSecond;  // in frames of the output
  std::int64_t at = from;
  const auto silence_until = [&](std::int64_t end) {
    while (at < end) {
      const std::int64_t frames = std::min<std::int64_t>(end - at, 4800);
      if (!write(kSilence.data(), static_cast<std::size_t>(frames) * kChannels)) return false;
      at += frames;
    }
    return true;
  };
  if (file_) {
    try {
      // Starts a little early, because sound comes in blocks and only whole ones are returned.
      const Ms start_ms = std::max<Ms>(from_us / 1000 - 200, 0);
      run_filters(
          *file_, MediaKind::audio,
          "aresample=48000,aformat=sample_fmts=flt:channel_layouts=stereo",
          [&](const AVFrame& block) {
            const std::int64_t end = block.pts + block.nb_samples;
            if (end <= at) return !stopping_.load();
            if (!silence_until(block.pts)) return false;
            const std::int64_t skipped = at - block.pts;
            const auto* samples = reinterpret_cast<const float*>(block.data[0]);
            if (!write(samples + skipped * kChannels,
                       static_cast<std::size_t>(end - at) * kChannels)) {
              return false;
            }
            at = end;
            return true;
          },
          start_ms);
    } catch (const std::exception&) {  // NOLINT(bugprone-empty-catch)
      // Damaged sound: go on with silence, so that the pictures still play.
    }
  }
  while (silence_until(at + kRate)) {
  }
}

}  // namespace editor
