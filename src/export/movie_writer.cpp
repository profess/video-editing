#include "export/movie_writer.hpp"

#include <algorithm>
#include <array>
#include <deque>
#include <limits>
#include <optional>

#include "export/encoded_file.hpp"

extern "C" {
#include <libavutil/mem.h>
#include <libavutil/opt.h>
#include <libswscale/swscale.h>
}

namespace editor {
namespace {

using namespace av;
using Codec = ExportOptions::Codec;
using Quality = ExportOptions::Quality;
using Scaler = std::unique_ptr<SwsContext, decltype(&sws_freeContext)>;

/// 1 to 100, for the encoder; measured in plans/results/26-export-options.md. H.264 at 70 looks
/// like x264 at CRF 18.
int quality_of(Codec codec, Quality quality) {
  const bool h264 = codec == Codec::h264;
  switch (quality) {
    case Quality::small:
      return h264 ? 50 : 45;
    case Quality::high:
      return h264 ? 85 : 80;
    case Quality::normal:
      break;
  }
  return h264 ? 70 : 65;
}

const char* encoder_of(Codec codec) {
  switch (codec) {
    case Codec::hevc:
      return "hevc_videotoolbox";
    case Codec::prores:
      return "prores_videotoolbox";
    case Codec::h264:
      break;
  }
  return "h264_videotoolbox";
}

/// Which format this Mac can't write.
const char* refusal_of(Codec codec) {
  switch (codec) {
    case Codec::hevc:
      return "this Mac can't write HEVC in this size";
    case Codec::prores:
      return "this Mac can't write ProRes in this size";
    case Codec::h264:
      break;
  }
  return "this Mac can't write H.264 in this size";
}

/// How the captions look if the player doesn't say: what FFmpeg's `encode_sample_description`
/// (libavcodec/movtextenc.c) writes by default. Without it players may show nothing.
constexpr std::array<std::uint8_t, 48> kCaptionLook = {
    0x00, 0x00, 0x00, 0x00,                          // flags
    0x01, 0xFF,                                      // centred, at the bottom
    0x00, 0x00, 0x00, 0x00,                          // background
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,  // box
    0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x12,  // style: letters, font 1, size 18
    0xFF, 0xFF, 0xFF, 0xFF,                          // white
    0x00, 0x00, 0x00, 0x12, 'f',  't',  'a',  'b',   // the fonts
    0x00, 0x01, 0x00, 0x01, 0x05, 'S',  'e',  'r',  'i', 'f'};

}  // namespace

struct MovieWriter::State {
  EncodedFile file;
  std::optional<SoundStream> sound;
  Decoder video;  // FFmpeg has one type for both
  AVStream* video_stream = nullptr;
  Scaler to_yuv{nullptr, sws_freeContext};
  Frame picture;
  std::int64_t pictures = 0;
  AVStream* caption_stream = nullptr;
  std::deque<Cue> captions;  // those that aren't written yet

  void open_video(const Format& format);
  void open_captions(const std::vector<Cue>& cues);
  /// Those that begin before a time.
  void write_captions(Ms before);
};

void MovieWriter::State::open_video(const Format& format) {
  const bool prores = format.codec == Codec::prores;
  const AVCodec* codec = EncodedFile::encoder(encoder_of(format.codec));
  video.reset(allocated(avcodec_alloc_context3(codec)));
  video->width = format.size.width;
  video->height = format.size.height;
  video->pix_fmt = prores ? AV_PIX_FMT_P210LE : AV_PIX_FMT_NV12;
  video->time_base = {1, format.fps};
  video->framerate = {format.fps, 1};
  video->color_range = AVCOL_RANGE_MPEG;
  video->colorspace = AVCOL_SPC_BT709;
  video->color_primaries = AVCOL_PRI_BT709;
  video->color_trc = AVCOL_TRC_BT709;
  video->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
  if (prores) {
    video->profile = AV_PROFILE_PRORES_HQ;
  } else {
    video->profile = format.codec == Codec::h264 ? AV_PROFILE_H264_HIGH : AV_PROFILE_HEVC_MAIN;
    video->gop_size = 2 * format.fps;
    video->flags |= AV_CODEC_FLAG_QSCALE;
    video->global_quality = quality_of(format.codec, format.quality) * FF_QP2LAMBDA;
  }
  av_opt_set_int(video->priv_data, "allow_sw", 1, 0);
  check(avcodec_open2(video.get(), codec, nullptr), refusal_of(format.codec));
  video_stream = &file.add_stream(*video);
  // The name that QuickTime knows.
  if (format.codec == Codec::hevc) {
    video_stream->codecpar->codec_tag = MKTAG('h', 'v', 'c', '1');
  }

  picture.reset(allocated(av_frame_alloc()));
  picture->format = video->pix_fmt;
  picture->width = video->width;
  picture->height = video->height;
  picture->color_range = video->color_range;
  picture->colorspace = video->colorspace;
  picture->color_primaries = video->color_primaries;
  picture->color_trc = video->color_trc;
  check(av_frame_get_buffer(picture.get(), 0), kWriteFailed);

  to_yuv.reset(allocated(
      sws_getContext(video->width, video->height, AV_PIX_FMT_RGB0, video->width, video->height,
                     video->pix_fmt, SWS_BILINEAR | SWS_ACCURATE_RND, nullptr, nullptr, nullptr)));
  const int* bt709 = sws_getCoefficients(SWS_CS_ITU709);
  sws_setColorspaceDetails(to_yuv.get(), bt709, 1, bt709, 0, 0, 1 << 16, 1 << 16);
}

void MovieWriter::State::open_captions(const std::vector<Cue>& cues) {
  const std::vector<Cue> pieces = without_overlaps(cues);
  captions.assign(pieces.begin(), pieces.end());
  caption_stream = &file.add_stream();
  caption_stream->time_base = {1, 1000};
  AVCodecParameters& facts = *caption_stream->codecpar;
  facts.codec_type = AVMEDIA_TYPE_SUBTITLE;
  facts.codec_id = AV_CODEC_ID_MOV_TEXT;
  facts.extradata = static_cast<std::uint8_t*>(
      allocated(av_mallocz(kCaptionLook.size() + AV_INPUT_BUFFER_PADDING_SIZE)));
  std::ranges::copy(kCaptionLook, facts.extradata);
  facts.extradata_size = static_cast<int>(kCaptionLook.size());
  av_dict_set(&caption_stream->metadata, "language", "und", 0);
}

void MovieWriter::State::write_captions(Ms before) {
  while (!captions.empty() && captions.front().start_ms < before) {
    const Cue& cue = captions.front();
    const Packet packet(allocated(av_packet_alloc()));
    const int length = static_cast<int>(cue.text.size());
    check(av_new_packet(packet.get(), length + 2), kWriteFailed);
    packet->data[0] = static_cast<std::uint8_t>(length >> 8);
    packet->data[1] = static_cast<std::uint8_t>(length);
    std::ranges::copy(cue.text, packet->data + 2);
    packet->pts = packet->dts = cue.start_ms;
    packet->duration = cue.end_ms - cue.start_ms;
    packet->flags |= AV_PKT_FLAG_KEY;
    packet->stream_index = caption_stream->index;
    av_packet_rescale_ts(packet.get(), {1, 1000}, caption_stream->time_base);
    file.write(*packet);
    captions.pop_front();
  }
}

MovieWriter::MovieWriter(const std::filesystem::path& path, const Format& format,
                         const std::vector<Cue>& captions)
    : state_(new State{.file = {path, format.codec == Codec::prores ? "mov" : "mp4"}}) {
  State& s = *state_;
  s.open_video(format);
  s.sound.emplace(
      s.file, format.codec == Codec::prores ? SoundStream::Format::pcm : SoundStream::Format::aac);
  if (!captions.empty()) s.open_captions(captions);
  // The index goes to the front, so that the file can play while it loads.
  s.file.begin("movflags", "+faststart");
}

MovieWriter::~MovieWriter() = default;

void MovieWriter::add_picture(const std::uint8_t* rgba) {
  State& s = *state_;
  // The encoder may still hold the last one's memory.
  check(av_frame_make_writable(s.picture.get()), kWriteFailed);
  const int stride = s.video->width * 4;
  sws_scale(s.to_yuv.get(), &rgba, &stride, 0, s.video->height, s.picture->data,
            s.picture->linesize);
  s.picture->pts = s.pictures++;
  s.file.encode(*s.video, *s.video_stream, s.picture.get());
  s.write_captions(s.pictures * 1000 / s.video->framerate.num);
}

void MovieWriter::add_sound(const float* samples, std::int64_t frames) {
  state_->sound->add(samples, frames);
}

void MovieWriter::finish() {
  State& s = *state_;
  s.write_captions(std::numeric_limits<Ms>::max());
  s.sound->finish();
  s.file.encode(*s.video, *s.video_stream, nullptr);
  s.file.finish();
}

}  // namespace editor
