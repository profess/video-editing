#include "processing/voice.hpp"

#include <AudioToolbox/AudioToolbox.h>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstring>
#include <vector>

#include "media/media_file.hpp"
#include "media/sound_reader.hpp"
#include "processing/made_writer.hpp"

namespace editor {
namespace {

constexpr UInt32 kBlock = 4096;
constexpr const char* kPrefix = "voice=";

void check(OSStatus status) {
  if (status != noErr) throw MediaError("macOS could not isolate the voice");
}

/// The audio unit, which takes what is in `input` with every call of `render`.
class VoiceUnit {
 public:
  explicit VoiceUnit(int percent) {
    const AudioComponentDescription wanted{.componentType = kAudioUnitType_Effect,
                                           .componentSubType = kAudioUnitSubType_AUSoundIsolation,
                                           .componentManufacturer = kAudioUnitManufacturer_Apple};
    AudioComponent component = AudioComponentFindNext(nullptr, &wanted);
    if (!component) throw MediaError("this Mac can't isolate voices");
    check(AudioComponentInstanceNew(component, &unit_));
    try {
      set_up(percent);
    } catch (...) {
      AudioComponentInstanceDispose(unit_);
      throw;
    }
  }
  ~VoiceUnit() {
    AudioUnitUninitialize(unit_);
    AudioComponentInstanceDispose(unit_);
  }
  VoiceUnit(const VoiceUnit&) = delete;
  VoiceUnit& operator=(const VoiceUnit&) = delete;

  /// By how many samples the result is late.
  std::int64_t latency() const {
    Float64 seconds = 0;
    UInt32 size = sizeof seconds;
    check(AudioUnitGetProperty(unit_, kAudioUnitProperty_Latency, kAudioUnitScope_Global, 0,
                               &seconds, &size));
    return std::llround(seconds * SoundReader::kRate);
  }

  std::vector<float> input = std::vector<float>(kBlock);

  void render(std::vector<float>& out) {
    AudioTimeStamp time{};
    time.mSampleTime = static_cast<Float64>(done_);
    time.mFlags = kAudioTimeStampSampleTimeValid;
    AudioBufferList list{.mNumberBuffers = 1,
                         .mBuffers = {{1, kBlock * UInt32{sizeof(float)}, out.data()}}};
    AudioUnitRenderActionFlags flags = 0;
    check(AudioUnitRender(unit_, &flags, &time, 0, kBlock, &list));
    // It may answer with a buffer of its own.
    if (list.mBuffers[0].mData != out.data()) {
      std::memcpy(out.data(), list.mBuffers[0].mData, kBlock * sizeof(float));
    }
    done_ += kBlock;
  }

 private:
  void set_up(int percent) {
    const AudioStreamBasicDescription format{
        .mSampleRate = SoundReader::kRate,
        .mFormatID = kAudioFormatLinearPCM,
        .mFormatFlags = static_cast<AudioFormatFlags>(kAudioFormatFlagsNativeFloatPacked) |
                        kAudioFormatFlagIsNonInterleaved,
        .mBytesPerPacket = sizeof(float),
        .mFramesPerPacket = 1,
        .mBytesPerFrame = sizeof(float),
        .mChannelsPerFrame = 1,
        .mBitsPerChannel = 32,
        .mReserved = 0};
    for (const AudioUnitScope scope : {kAudioUnitScope_Input, kAudioUnitScope_Output}) {
      check(AudioUnitSetProperty(unit_, kAudioUnitProperty_StreamFormat, scope, 0, &format,
                                 sizeof format));
    }
    check(AudioUnitSetProperty(unit_, kAudioUnitProperty_MaximumFramesPerSlice,
                               kAudioUnitScope_Global, 0, &kBlock, sizeof kBlock));
    const AURenderCallbackStruct callback{give_input, this};
    check(AudioUnitSetProperty(unit_, kAudioUnitProperty_SetRenderCallback, kAudioUnitScope_Input,
                               0, &callback, sizeof callback));
    check(AudioUnitInitialize(unit_));
    check(AudioUnitSetParameter(unit_, kAUSoundIsolationParam_SoundToIsolate,
                                kAudioUnitScope_Global, 0, kAUSoundIsolationSoundType_Voice, 0));
    check(AudioUnitSetParameter(unit_, kAUSoundIsolationParam_WetDryMixPercent,
                                kAudioUnitScope_Global, 0, static_cast<float>(percent), 0));
  }

  static OSStatus give_input(void* self, AudioUnitRenderActionFlags*, const AudioTimeStamp*, UInt32,
                             UInt32 frames, AudioBufferList* list) {
    const std::vector<float>& input = static_cast<VoiceUnit*>(self)->input;
    if (frames > input.size()) return kAudioUnitErr_TooManyFramesToProcess;
    std::memcpy(list->mBuffers[0].mData, input.data(), frames * sizeof(float));
    return noErr;
  }

  AudioUnit unit_ = nullptr;
  std::int64_t done_ = 0;
};

int percent_of(const std::string& recipe) {
  int percent = 0;
  if (recipe.starts_with(kPrefix)) {
    std::from_chars(recipe.data() + std::strlen(kPrefix), recipe.data() + recipe.size(), percent);
  }
  if (percent < 1 || percent > 100) throw MediaError("the app can't make this kind of file");
  return percent;
}

}  // namespace

std::optional<Ms> make_sound(const std::filesystem::path& original, const std::string& recipe,
                             MadeRange range, const std::filesystem::path& output,
                             const std::function<bool(double)>& on_progress) {
  constexpr std::int64_t kPerMs = SoundReader::kRate / 1000;
  const std::int64_t start = range.start_ms * kPerMs;
  const std::int64_t length = (range.end_ms - range.start_ms) * kPerMs;
  VoiceUnit unit(percent_of(recipe));
  const std::int64_t late = unit.latency();
  SoundReader reader(original);
  MadeSoundWriter writer(output);

  std::vector<float> both(std::size_t{kBlock} * 2);
  std::vector<float> voice(kBlock);
  for (std::int64_t at = 0; at < length + late; at += kBlock) {
    std::ranges::fill(both, 0.0F);
    const std::int64_t left = std::clamp<std::int64_t>(length - at, 0, kBlock);
    if (left > 0) reader.read(start + at, both.data(), left);
    for (std::size_t i = 0; i < kBlock; ++i) unit.input[i] = (both[2 * i] + both[2 * i + 1]) / 2;
    unit.render(voice);

    const std::int64_t from = std::clamp<std::int64_t>(late - at, 0, kBlock);
    const std::int64_t to = std::clamp<std::int64_t>(length + late - at, 0, kBlock);
    for (std::size_t i = 0; i < kBlock; ++i) both[2 * i] = both[2 * i + 1] = voice[i];
    if (to > from) writer.add(both.data() + 2 * from, to - from);
    if (!on_progress(
            std::min(1.0, static_cast<double>(at + kBlock) / static_cast<double>(length + late)))) {
      return std::nullopt;
    }
  }
  writer.finish();
  return range.start_ms;
}

}  // namespace editor
