#include "processing/made_writer.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

#include "media/libav.hpp"
#include "media/media_file.hpp"

extern "C" {
#include <libavutil/channel_layout.h>
#include <libavutil/opt.h>
#include <libavutil/pixdesc.h>
}

namespace editor {
namespace {

using namespace av;

constexpr int kQuality = 80;
constexpr std::int64_t kKeyEveryUs = 500'000;
constexpr int kSampleRate = 48'000;
constexpr const char* kFailed = "the made file could not be written";

struct CloseOutput {
  void operator()(AVFormatContext* output) const {
    avio_closep(&output->pb);
    avformat_free_context(output);
  }
};

/// One stream in a file of its own.
struct Output {
  std::unique_ptr<AVFormatContext, CloseOutput> file;
  Decoder encoder;  // FFmpeg has one type for both
  AVStream* stream = nullptr;
  Packet packet{allocated(av_packet_alloc())};

  /// For an encoder that is open.
  void open(const std::filesystem::path& path) {
    AVFormatContext* made = nullptr;
    check(avformat_alloc_output_context2(&made, nullptr, "mp4", path.c_str()), kFailed);
    file.reset(made);
    stream = allocated(avformat_new_stream(file.get(), nullptr));
    check(avcodec_parameters_from_context(stream->codecpar, encoder.get()), kFailed);
    stream->time_base = encoder->time_base;
    stream->avg_frame_rate = encoder->framerate;
    check(avio_open(&file->pb, path.c_str(), AVIO_FLAG_WRITE), kFailed);
    check(avformat_write_header(file.get(), nullptr), kFailed);
  }

  /// Null ends the stream.
  void encode(const AVFrame* frame) {
    check(avcodec_send_frame(encoder.get(), frame), kFailed);
    while (true) {
      const int result = avcodec_receive_packet(encoder.get(), packet.get());
      if (result == AVERROR(EAGAIN) || result == AVERROR_EOF) return;
      check(result, kFailed);
      packet->stream_index = stream->index;
      av_packet_rescale_ts(packet.get(), encoder->time_base, stream->time_base);
      check(av_interleaved_write_frame(file.get(), packet.get()), kFailed);
    }
  }

  void finish() {
    encode(nullptr);
    check(av_write_trailer(file.get()), kFailed);
    check(avio_closep(&file->pb), kFailed);  // tells whether everything reached the disk
  }
};

Decoder encoder_named(const char* name) {
  const AVCodec* codec = avcodec_find_encoder_by_name(name);
  if (!codec) throw MediaError("this build can't make this kind of file");
  return Decoder(allocated(avcodec_alloc_context3(codec)));
}

void release_buffer(void* buffer, std::uint8_t*) {
  CVPixelBufferRelease(static_cast<CVPixelBufferRef>(buffer));
}

}  // namespace

PictureFormat format_of(const AVFrame& frame, double rate) {
  const auto* format = av_pix_fmt_desc_get(static_cast<AVPixelFormat>(frame.format));
  return {.width = frame.width,
          .height = frame.height,
          .rate = rate,
          .matrix = frame.colorspace,
          .primaries = frame.color_primaries,
          .transfer = frame.color_trc,
          .full_range = frame.color_range == AVCOL_RANGE_JPEG,
          .deep = format->comp[0].depth > 8};
}

// --- pictures ---

struct PictureWriter::State : Output {
  Frame frame{allocated(av_frame_alloc())};
  std::int64_t last_key = -kKeyEveryUs;
};

PictureWriter::PictureWriter(const std::filesystem::path& path, const PictureFormat& format)
    : state_(std::make_unique<State>()) {
  State& s = *state_;
  s.encoder = encoder_named(format.h264 ? "h264_videotoolbox" : "hevc_videotoolbox");
  AVCodecContext& encoder = *s.encoder;
  encoder.width = format.width;
  encoder.height = format.height;
  encoder.pix_fmt = AV_PIX_FMT_VIDEOTOOLBOX;
  encoder.sw_pix_fmt = format.deep ? AV_PIX_FMT_P010 : AV_PIX_FMT_NV12;
  encoder.time_base = {1, 1'000'000};
  encoder.framerate = av_d2q(format.rate, 100'000);
  encoder.gop_size = 1000;  // the key frames are asked for by time
  encoder.max_b_frames = 0;
  if (!format.h264) {
    encoder.profile = format.deep ? AV_PROFILE_HEVC_MAIN_10 : AV_PROFILE_HEVC_MAIN;
    encoder.codec_tag = MKTAG('h', 'v', 'c', '1');
  }
  encoder.color_range = format.full_range ? AVCOL_RANGE_JPEG : AVCOL_RANGE_MPEG;
  encoder.colorspace = static_cast<AVColorSpace>(format.matrix);
  encoder.color_primaries = static_cast<AVColorPrimaries>(format.primaries);
  encoder.color_trc = static_cast<AVColorTransferCharacteristic>(format.transfer);
  encoder.flags |= AV_CODEC_FLAG_QSCALE | AV_CODEC_FLAG_GLOBAL_HEADER;
  encoder.global_quality = kQuality * FF_QP2LAMBDA;
  av_opt_set_int(encoder.priv_data, "allow_sw", 1, 0);
  check(avcodec_open2(&encoder, nullptr, nullptr), kFailed);
  s.open(path);
}

PictureWriter::~PictureWriter() = default;

void PictureWriter::add(const PixelBuffer& picture, std::int64_t us) {
  State& s = *state_;
  av_frame_unref(s.frame.get());
  s.frame->format = s.encoder->pix_fmt;
  s.frame->width = s.encoder->width;
  s.frame->height = s.encoder->height;
  s.frame->color_range = s.encoder->color_range;
  s.frame->colorspace = s.encoder->colorspace;
  s.frame->color_primaries = s.encoder->color_primaries;
  s.frame->color_trc = s.encoder->color_trc;
  s.frame->pts = us;
  s.frame->data[3] = reinterpret_cast<std::uint8_t*>(picture.get());
  s.frame->buf[0] = allocated(
      av_buffer_create(s.frame->data[3], 0, release_buffer, CVPixelBufferRetain(picture.get()), 0));
  if (us - s.last_key >= kKeyEveryUs) {
    s.frame->pict_type = AV_PICTURE_TYPE_I;
    s.last_key = us;
  }
  s.encode(s.frame.get());
}

void PictureWriter::finish() { state_->finish(); }

// --- sound ---

struct MadeSoundWriter::State : Output {
  Frame block{allocated(av_frame_alloc())};
  std::vector<float> waiting;  // samples that don't fill a block yet
  std::int64_t samples = 0;

  void encode_block(std::int64_t frames) {
    av_frame_unref(block.get());
    block->format = encoder->sample_fmt;
    block->sample_rate = kSampleRate;
    block->nb_samples = static_cast<int>(frames);
    check(av_channel_layout_copy(&block->ch_layout, &encoder->ch_layout), kFailed);
    check(av_frame_get_buffer(block.get(), 0), kFailed);
    for (int channel = 0; channel < 2; ++channel) {
      auto* out = reinterpret_cast<std::int32_t*>(block->data[channel]);
      for (std::int64_t i = 0; i < frames; ++i) {
        const double sample =
            std::clamp<double>(waiting[static_cast<std::size_t>(i * 2 + channel)], -1, 1);
        out[i] = static_cast<std::int32_t>(std::lround(sample * 8'388'607)) * 256;
      }
    }
    waiting.erase(waiting.begin(), waiting.begin() + frames * 2);
    block->pts = samples;
    samples += frames;
    encode(block.get());
  }
};

MadeSoundWriter::MadeSoundWriter(const std::filesystem::path& path)
    : state_(std::make_unique<State>()) {
  State& s = *state_;
  s.encoder = encoder_named("alac");
  s.encoder->sample_fmt = AV_SAMPLE_FMT_S32P;
  s.encoder->bits_per_raw_sample = 24;
  s.encoder->sample_rate = kSampleRate;
  s.encoder->ch_layout = AV_CHANNEL_LAYOUT_STEREO;
  s.encoder->time_base = {1, kSampleRate};
  s.encoder->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
  check(avcodec_open2(s.encoder.get(), nullptr, nullptr), kFailed);
  s.open(path);
}

MadeSoundWriter::~MadeSoundWriter() = default;

void MadeSoundWriter::add(const float* samples, std::int64_t frames) {
  State& s = *state_;
  s.waiting.insert(s.waiting.end(), samples, samples + frames * 2);
  const std::int64_t size = s.encoder->frame_size;
  while (static_cast<std::int64_t>(s.waiting.size()) >= size * 2) s.encode_block(size);
}

void MadeSoundWriter::finish() {
  State& s = *state_;
  if (!s.waiting.empty()) s.encode_block(static_cast<std::int64_t>(s.waiting.size()) / 2);
  s.finish();
}

}  // namespace editor
