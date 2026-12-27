#include "export/movie_writer.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

#include "media/libav.hpp"
#include "media/media_file.hpp"
#include "playback/audio_plan.hpp"

extern "C" {
#include <libavutil/channel_layout.h>
#include <libavutil/opt.h>
#include <libswscale/swscale.h>
}

namespace editor {
namespace {

using namespace av;

constexpr std::int64_t kSoundBitRate = 192'000;
constexpr const char* kFailed = "the video could not be written";

struct CloseOutput {
  void operator()(AVFormatContext* output) const {
    avio_closep(&output->pb);
    avformat_free_context(output);
  }
};
using Encoder = Decoder;  // FFmpeg has one type for both
using Scaler = std::unique_ptr<SwsContext, decltype(&sws_freeContext)>;

const AVCodec* encoder(const char* name) {
  const AVCodec* codec = avcodec_find_encoder_by_name(name);
  if (!codec) throw MediaError("this build can't write MP4 files");
  return codec;
}

}  // namespace

struct MovieWriter::State {
  std::unique_ptr<AVFormatContext, CloseOutput> output;
  Encoder video, sound;
  AVStream* video_stream = nullptr;
  AVStream* sound_stream = nullptr;
  Scaler to_yuv{nullptr, sws_freeContext};
  Frame picture, block;
  Packet packet;
  int source_width = 0;
  std::int64_t pictures = 0;
  std::int64_t samples = 0;
  std::vector<float> waiting;  // samples that don't fill a block yet

  void open_video(const Format& format);
  void open_sound();
  AVStream* add_stream(const AVCodecContext& codec);
  /// Null ends the stream.
  void encode(AVCodecContext& codec, const AVStream& stream, const AVFrame* frame);
  void encode_block(std::int64_t frames);
};

void MovieWriter::State::open_video(const Format& format) {
  const AVCodec* codec = encoder("h264_videotoolbox");
  video.reset(allocated(avcodec_alloc_context3(codec)));
  video->width = format.width & ~1;
  video->height = format.height & ~1;
  video->pix_fmt = AV_PIX_FMT_NV12;
  video->time_base = {1, format.fps};
  video->framerate = {format.fps, 1};
  video->gop_size = 2 * format.fps;
  video->profile = AV_PROFILE_H264_HIGH;
  video->color_range = AVCOL_RANGE_MPEG;
  video->colorspace = AVCOL_SPC_BT709;
  video->color_primaries = AVCOL_PRI_BT709;
  video->color_trc = AVCOL_TRC_BT709;
  video->flags |= AV_CODEC_FLAG_QSCALE | AV_CODEC_FLAG_GLOBAL_HEADER;
  video->global_quality = format.quality * FF_QP2LAMBDA;
  av_opt_set_int(video->priv_data, "allow_sw", 1, 0);
  check(avcodec_open2(video.get(), codec, nullptr), kFailed);
  video_stream = add_stream(*video);

  picture.reset(allocated(av_frame_alloc()));
  picture->format = video->pix_fmt;
  picture->width = video->width;
  picture->height = video->height;
  picture->color_range = video->color_range;
  picture->colorspace = video->colorspace;
  picture->color_primaries = video->color_primaries;
  picture->color_trc = video->color_trc;
  check(av_frame_get_buffer(picture.get(), 0), kFailed);

  source_width = format.width;
  to_yuv.reset(allocated(
      sws_getContext(video->width, video->height, AV_PIX_FMT_RGB0, video->width, video->height,
                     AV_PIX_FMT_NV12, SWS_BILINEAR | SWS_ACCURATE_RND, nullptr, nullptr, nullptr)));
  const int* bt709 = sws_getCoefficients(SWS_CS_ITU709);
  sws_setColorspaceDetails(to_yuv.get(), bt709, 1, bt709, 0, 0, 1 << 16, 1 << 16);
}

void MovieWriter::State::open_sound() {
  const AVCodec* codec = encoder("aac_at");
  sound.reset(allocated(avcodec_alloc_context3(codec)));
  sound->sample_fmt = AV_SAMPLE_FMT_S16;
  sound->sample_rate = kSampleRate;
  sound->ch_layout = AV_CHANNEL_LAYOUT_STEREO;
  sound->time_base = {1, kSampleRate};
  sound->bit_rate = kSoundBitRate;
  sound->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
  check(avcodec_open2(sound.get(), codec, nullptr), kFailed);
  sound_stream = add_stream(*sound);
  block.reset(allocated(av_frame_alloc()));
}

AVStream* MovieWriter::State::add_stream(const AVCodecContext& codec) {
  AVStream* stream = allocated(avformat_new_stream(output.get(), nullptr));
  check(avcodec_parameters_from_context(stream->codecpar, &codec), kFailed);
  stream->time_base = codec.time_base;
  stream->avg_frame_rate = codec.framerate;
  return stream;
}

void MovieWriter::State::encode(AVCodecContext& codec, const AVStream& stream,
                                const AVFrame* frame) {
  check(avcodec_send_frame(&codec, frame), kFailed);
  while (true) {
    const int result = avcodec_receive_packet(&codec, packet.get());
    if (result == AVERROR(EAGAIN) || result == AVERROR_EOF) return;
    check(result, kFailed);
    packet->stream_index = stream.index;
    av_packet_rescale_ts(packet.get(), codec.time_base, stream.time_base);
    check(av_interleaved_write_frame(output.get(), packet.get()), kFailed);
  }
}

/// Encodes the first `frames` of the waiting samples.
void MovieWriter::State::encode_block(std::int64_t frames) {
  av_frame_unref(block.get());
  block->format = sound->sample_fmt;
  block->sample_rate = kSampleRate;
  block->nb_samples = static_cast<int>(frames);
  check(av_channel_layout_copy(&block->ch_layout, &sound->ch_layout), kFailed);
  check(av_frame_get_buffer(block.get(), 0), kFailed);
  std::transform(
      waiting.begin(), waiting.begin() + frames * 2,
      reinterpret_cast<std::int16_t*>(block->data[0]), [](float sample) {
        return static_cast<std::int16_t>(std::lround(std::clamp(sample, -1.0F, 1.0F) * 32'767));
      });
  waiting.erase(waiting.begin(), waiting.begin() + frames * 2);
  block->pts = samples;
  samples += frames;
  encode(*sound, *sound_stream, block.get());
}

MovieWriter::MovieWriter(const std::filesystem::path& path, const Format& format)
    : state_(std::make_unique<State>()) {
  State& s = *state_;
  AVFormatContext* output = nullptr;
  check(avformat_alloc_output_context2(&output, nullptr, "mp4", path.c_str()), kFailed);
  s.output.reset(output);
  s.packet.reset(allocated(av_packet_alloc()));
  s.open_video(format);
  s.open_sound();
  check(avio_open(&s.output->pb, path.c_str(), AVIO_FLAG_WRITE), kFailed);
  // The index goes to the front, so that the file can play while it loads.
  AVDictionary* options = nullptr;
  av_dict_set(&options, "movflags", "+faststart", 0);
  const int result = avformat_write_header(s.output.get(), &options);
  av_dict_free(&options);
  check(result, kFailed);
}

MovieWriter::~MovieWriter() = default;

void MovieWriter::add_picture(const std::uint8_t* rgba) {
  State& s = *state_;
  // The encoder may still hold the last one's memory.
  check(av_frame_make_writable(s.picture.get()), kFailed);
  const int stride = s.source_width * 4;
  sws_scale(s.to_yuv.get(), &rgba, &stride, 0, s.video->height, s.picture->data,
            s.picture->linesize);
  s.picture->pts = s.pictures++;
  s.encode(*s.video, *s.video_stream, s.picture.get());
}

void MovieWriter::add_sound(const float* samples, std::int64_t frames) {
  State& s = *state_;
  s.waiting.insert(s.waiting.end(), samples, samples + frames * 2);
  const std::int64_t size = s.sound->frame_size > 0 ? s.sound->frame_size : 1024;
  while (static_cast<std::int64_t>(s.waiting.size()) >= size * 2) s.encode_block(size);
}

void MovieWriter::finish() {
  State& s = *state_;
  if (!s.waiting.empty()) s.encode_block(static_cast<std::int64_t>(s.waiting.size()) / 2);
  s.encode(*s.sound, *s.sound_stream, nullptr);
  s.encode(*s.video, *s.video_stream, nullptr);
  check(av_write_trailer(s.output.get()), kFailed);
  check(avio_closep(&s.output->pb), kFailed);  // tells whether everything reached the disk
}

}  // namespace editor
