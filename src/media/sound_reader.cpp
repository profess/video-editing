#include "media/sound_reader.hpp"

#include <algorithm>
#include <cstdlib>
#include <vector>

#include "media/libav.hpp"
#include "media/media_file.hpp"

extern "C" {
#include <libavutil/channel_layout.h>
#include <libswresample/swresample.h>
}

namespace editor {
namespace {

using namespace av;

constexpr std::int64_t kRate = SoundReader::kRate;
constexpr AVRational kSamples{1, SoundReader::kRate};
/// Compressed sound needs what comes before to decode cleanly.
constexpr std::int64_t kEarlier = kRate / 5;
/// Smaller differences between a block's time and the end of the one before are rounding.
constexpr std::int64_t kTolerance = kRate / 50;
/// A jump ahead by less than this reads on instead of seeking.
constexpr std::int64_t kNear = kRate;

using Resampler = std::unique_ptr<SwrContext, Freer<SwrContext, swr_free>>;

}  // namespace

struct SoundReader::State {
  Input input;
  AVStream* stream = nullptr;
  Decoder decoder;
  Packet packet;
  Frame frame;
  std::int64_t origin = 0;  // of the file, in stream time
  bool at_end = false;      // of the packets
  bool drained = false;     // nothing more comes out

  Resampler resampler;
  int format = -1;
  int sample_rate = 0;
  AVChannelLayout layout{};

  /// Decoded samples that begin at sample `start` of the file.
  std::vector<float> samples;
  std::int64_t start = 0;
  bool positioned = false;  // false right after a seek
  /// Everything from here on is in `samples` or still to be decoded.
  std::int64_t known_from = 0;

  State() = default;
  State(const State&) = delete;
  State& operator=(const State&) = delete;
  ~State() { av_channel_layout_uninit(&layout); }

  std::int64_t end() const { return start + static_cast<std::int64_t>(samples.size()) / kChannels; }

  void seek(std::int64_t sample) {
    // May lie before 0, where compressed files keep the packet that the first samples need.
    const std::int64_t at = av_rescale_q(sample - kEarlier, kSamples, stream->time_base) + origin;
    if (avformat_seek_file(input.get(), stream->index, INT64_MIN, at, at, 0) < 0) {
      // Before the first packet, or no list of positions: from the beginning.
      avformat_seek_file(input.get(), stream->index, INT64_MIN, std::min<std::int64_t>(at, 0),
                         INT64_MAX, 0);
    }
    avcodec_flush_buffers(decoder.get());
    resampler.reset();
    samples.clear();
    at_end = false;
    drained = false;
    positioned = false;
  }

  void prepare_resampler() {
    if (resampler && frame->format == format && frame->sample_rate == sample_rate &&
        av_channel_layout_compare(&frame->ch_layout, &layout) == 0) {
      return;
    }
    const AVChannelLayout stereo = AV_CHANNEL_LAYOUT_STEREO;
    AVChannelLayout from{};
    if (frame->ch_layout.order == AV_CHANNEL_ORDER_UNSPEC) {
      av_channel_layout_default(&from, frame->ch_layout.nb_channels);
    } else {
      av_channel_layout_copy(&from, &frame->ch_layout);
    }
    SwrContext* made = nullptr;
    const int result = swr_alloc_set_opts2(&made, &stereo, AV_SAMPLE_FMT_FLT, kRate, &from,
                                           static_cast<AVSampleFormat>(frame->format),
                                           frame->sample_rate, 0, nullptr);
    av_channel_layout_uninit(&from);
    resampler.reset(made);
    check(result, "cannot convert the sound");
    check(swr_init(resampler.get()), "cannot convert the sound");
    format = frame->format;
    sample_rate = frame->sample_rate;
    av_channel_layout_copy(&layout, &frame->ch_layout);
  }

  /// Converts a decoded frame, or what the resampler still holds, to the end of `samples`.
  void convert(const AVFrame* from) {
    const int most = swr_get_out_samples(resampler.get(), from ? from->nb_samples : 0);
    if (most <= 0) return;
    const std::size_t used = samples.size();
    samples.resize(used + static_cast<std::size_t>(most * kChannels));
    auto* out = reinterpret_cast<std::uint8_t*>(samples.data() + used);
    const int got =
        swr_convert(resampler.get(), &out, most,
                    from ? const_cast<const std::uint8_t**>(from->extended_data) : nullptr,
                    from ? from->nb_samples : 0);
    samples.resize(used + static_cast<std::size_t>(std::max(got, 0) * kChannels));
  }

  /// Appends the frame's samples at the place its time says.
  void take_frame() {
    prepare_resampler();
    const std::int64_t held = swr_get_delay(resampler.get(), kRate);
    if (frame->best_effort_timestamp != AV_NOPTS_VALUE) {
      const std::int64_t at =
          av_rescale_q(frame->best_effort_timestamp - origin, stream->time_base, kSamples);
      if (!positioned) {
        start = at;
        positioned = true;
      } else if (const std::int64_t gap = at - (end() + held); std::abs(gap) > kTolerance) {
        // A hole gets silence; what would come twice is dropped.
        const std::int64_t length = static_cast<std::int64_t>(samples.size()) / kChannels + gap;
        samples.resize(static_cast<std::size_t>(std::max<std::int64_t>(length, 0) * kChannels));
      }
    }
    convert(frame.get());
  }

  /// Decodes a little more.
  void decode() {
    while (true) {
      const int result = avcodec_receive_frame(decoder.get(), frame.get());
      if (result >= 0) {
        take_frame();
        av_frame_unref(frame.get());
        return;
      }
      if (at_end) {
        if (resampler) convert(nullptr);
        drained = true;
        return;
      }
      do {
        av_packet_unref(packet.get());
        at_end = av_read_frame(input.get(), packet.get()) < 0;
      } while (!at_end && packet->stream_index != stream->index);
      // A damaged packet is skipped.
      avcodec_send_packet(decoder.get(), at_end ? nullptr : packet.get());
      av_packet_unref(packet.get());
    }
  }

  void drop_before(std::int64_t sample) {
    const std::int64_t count = std::clamp<std::int64_t>(sample - start, 0, end() - start);
    samples.erase(samples.begin(), samples.begin() + count * kChannels);
    start += count;
  }
};

SoundReader::SoundReader(const std::filesystem::path& path) : state_(std::make_unique<State>()) {
  State& s = *state_;
  s.input = open(path);
  s.stream = audio_stream(*s.input);
  if (!s.stream) throw MediaError("the file has no audio");
  for (unsigned i = 0; i < s.input->nb_streams; ++i) {
    if (s.input->streams[i] != s.stream) s.input->streams[i]->discard = AVDISCARD_ALL;
  }
  const AVCodec* codec = avcodec_find_decoder(s.stream->codecpar->codec_id);
  if (!codec) throw MediaError("the file's format is not supported");
  s.decoder.reset(allocated(avcodec_alloc_context3(codec)));
  check(avcodec_parameters_to_context(s.decoder.get(), s.stream->codecpar),
        "cannot decode the file");
  s.decoder->pkt_timebase = s.stream->time_base;
  check(avcodec_open2(s.decoder.get(), codec, nullptr), "cannot decode the file");
  s.packet.reset(allocated(av_packet_alloc()));
  s.frame.reset(allocated(av_frame_alloc()));
  s.origin = av_rescale_q(av::origin(*s.input), AV_TIME_BASE_Q, s.stream->time_base);
}

SoundReader::~SoundReader() = default;

void SoundReader::read(std::int64_t from, float* out, std::int64_t frames) {
  State& s = *state_;
  std::fill(out, out + frames * kChannels, 0.0F);
  if (from < s.known_from || from > std::max(s.end(), s.known_from) + kNear) {
    s.seek(from);
    s.known_from = from;
  }
  const std::int64_t until = from + frames;
  while (!s.drained && (!s.positioned || s.end() < until)) {
    s.decode();
    s.drop_before(from);
  }
  const std::int64_t first = std::max(from, s.start);
  const std::int64_t last = std::min(until, s.end());
  if (first < last) {
    std::copy_n(s.samples.data() + (first - s.start) * kChannels, (last - first) * kChannels,
                out + (first - from) * kChannels);
  }
  s.drop_before(until);
  s.known_from = until;
}

}  // namespace editor
