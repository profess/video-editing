#include "engine/video/video_decoder.hpp"

#include <algorithm>
#include <array>
#include <utility>

#include "media/libav.hpp"
#include "media/media_file.hpp"

extern "C" {
#include <libavutil/hwcontext.h>
#include <libavutil/pixdesc.h>
#include <libswscale/swscale.h>
}

namespace editor {
namespace {

using namespace av;

constexpr AVRational kMicroseconds{1, 1'000'000};
using Device = std::unique_ptr<AVBufferRef, Freer<AVBufferRef, av_buffer_unref>>;

/// Chooses hardware decoding if it is offered, else FFmpeg's own decoder.
AVPixelFormat choose_format(AVCodecContext* /*decoder*/, const AVPixelFormat* offered) {
  const AVPixelFormat* software = nullptr;
  for (const AVPixelFormat* format = offered; *format != AV_PIX_FMT_NONE; ++format) {
    if (*format == AV_PIX_FMT_VIDEOTOOLBOX) return *format;
    const bool hardware = (av_pix_fmt_desc_get(*format)->flags & AV_PIX_FMT_FLAG_HWACCEL) != 0;
    if (!hardware && !software) software = format;
  }
  return software ? *software : AV_PIX_FMT_NONE;
}

Decoder open_decoder(const AVStream& stream, bool hardware) {
  const AVCodec* codec = avcodec_find_decoder(stream.codecpar->codec_id);
  if (!codec) throw MediaError("the file's format is not supported");
  Decoder decoder(allocated(avcodec_alloc_context3(codec)));
  check(avcodec_parameters_to_context(decoder.get(), stream.codecpar), "cannot decode the file");
  decoder->pkt_timebase = stream.time_base;
  if (hardware) {
    AVBufferRef* device = nullptr;
    check(av_hwdevice_ctx_create(&device, AV_HWDEVICE_TYPE_VIDEOTOOLBOX, nullptr, nullptr, 0),
          "cannot decode in hardware");
    decoder->hw_device_ctx = device;  // now owned by the decoder
    decoder->get_format = choose_format;
    decoder->thread_count = 1;  // the hardware is one queue
  } else {
    decoder->thread_count = 0;  // as many as there are cores
  }
  check(avcodec_open2(decoder.get(), codec, nullptr), "cannot decode the file");
  return decoder;
}

Colour colour_of(const AVFrame& frame) {
  Colour colour;
  switch (frame.colorspace) {
    case AVCOL_SPC_BT709:
      colour.matrix = Colour::Matrix::bt709;
      break;
    case AVCOL_SPC_BT2020_NCL:
    case AVCOL_SPC_BT2020_CL:
      colour.matrix = Colour::Matrix::bt2020;
      break;
    case AVCOL_SPC_BT470BG:
    case AVCOL_SPC_SMPTE170M:
      colour.matrix = Colour::Matrix::bt601;
      break;
    default:
      colour.matrix = std::min(frame.width, frame.height) >= 720 ? Colour::Matrix::bt709
                                                                 : Colour::Matrix::bt601;
  }
  if (frame.color_trc == AVCOL_TRC_ARIB_STD_B67) colour.transfer = Colour::Transfer::hlg;
  if (frame.color_trc == AVCOL_TRC_SMPTE2084) colour.transfer = Colour::Transfer::pq;
  colour.full_range = frame.color_range == AVCOL_RANGE_JPEG;
  return colour;
}

using Pixels = decltype(Picture::pixels);

Pixels keep(CVPixelBufferRef buffer) { return {buffer, CVPixelBufferRelease}; }

}  // namespace

struct VideoDecoder::State {
  Input input;
  AVStream* stream = nullptr;
  Decoder decoder;
  Packet packet;
  Frame frame;
  bool hardware = true;
  bool at_end = false;
  std::int64_t origin = 0;  // of the file, in stream time
  /// How far the time a frame is decoded lies before the time it is shown, in stream time.
  std::int64_t reorder = 0;
  std::unique_ptr<SwsContext, decltype(&sws_freeContext)> scaler{nullptr, sws_freeContext};

  std::int64_t to_us(std::int64_t time) const {
    return av_rescale_q(time - origin, stream->time_base, kMicroseconds);
  }
  /// In stream time, for looking up the key frame. Half a µs of rounding must not push a key
  /// frame's own time in front of it.
  std::int64_t to_lookup(std::int64_t us) const {
    return av_rescale_q_rnd(us + 1, kMicroseconds, stream->time_base, AV_ROUND_DOWN) + origin -
           reorder;
  }

  /// The next frame from the decoder, or false at the end.
  bool receive() {
    while (true) {
      const int result = avcodec_receive_frame(decoder.get(), frame.get());
      if (result >= 0) return true;
      if (at_end) return false;  // everything it held back has come out
      if (result != AVERROR(EAGAIN) && result != AVERROR_EOF) {
        check(result, "cannot decode the file");
      }
      do {
        av_packet_unref(packet.get());
        at_end = av_read_frame(input.get(), packet.get()) < 0;
      } while (!at_end && packet->stream_index != stream->index);
      // A damaged packet is skipped, as when the file is analyzed.
      avcodec_send_packet(decoder.get(), at_end ? nullptr : packet.get());
      av_packet_unref(packet.get());
    }
  }

  /// The frame's picture in memory the GPU can read: as it is from the hardware, else copied.
  Pixels pixels() {
    if (frame->format == AV_PIX_FMT_VIDEOTOOLBOX) {
      return keep(CVPixelBufferRetain(reinterpret_cast<CVPixelBufferRef>(frame->data[3])));
    }
    const auto* format = av_pix_fmt_desc_get(static_cast<AVPixelFormat>(frame->format));
    const bool deep = format->comp[0].depth > 8;
    const bool full = frame->color_range == AVCOL_RANGE_JPEG;
    const OSType type = deep ? (full ? kCVPixelFormatType_420YpCbCr10BiPlanarFullRange
                                     : kCVPixelFormatType_420YpCbCr10BiPlanarVideoRange)
                             : (full ? kCVPixelFormatType_420YpCbCr8BiPlanarFullRange
                                     : kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange);
    CFDictionaryRef empty =
        CFDictionaryCreate(nullptr, nullptr, nullptr, 0, &kCFTypeDictionaryKeyCallBacks,
                           &kCFTypeDictionaryValueCallBacks);
    const void* key = kCVPixelBufferIOSurfacePropertiesKey;
    const void* value = empty;
    CFDictionaryRef options = CFDictionaryCreate(
        nullptr, &key, &value, 1, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    CVPixelBufferRef buffer = nullptr;
    const CVReturn made =
        CVPixelBufferCreate(nullptr, frame->width, frame->height, type, options, &buffer);
    CFRelease(options);
    CFRelease(empty);
    if (made != kCVReturnSuccess) throw std::bad_alloc();
    Pixels result = keep(buffer);

    const auto source = static_cast<AVPixelFormat>(frame->format);
    scaler.reset(sws_getCachedContext(
        scaler.release(), frame->width, frame->height, source, frame->width, frame->height,
        deep ? AV_PIX_FMT_P010 : AV_PIX_FMT_NV12, SWS_BILINEAR, nullptr, nullptr, nullptr));
    if (!scaler) throw MediaError("the file's format is not supported");
    const int* matrix = sws_getCoefficients(SWS_CS_DEFAULT);
    sws_setColorspaceDetails(scaler.get(), matrix, full, matrix, full, 0, 1 << 16, 1 << 16);
    CVPixelBufferLockBaseAddress(buffer, 0);
    std::array<std::uint8_t*, 4> planes{};
    std::array<int, 4> strides{};
    for (std::size_t i = 0; i < 2; ++i) {
      planes[i] = static_cast<std::uint8_t*>(CVPixelBufferGetBaseAddressOfPlane(buffer, i));
      strides[i] = static_cast<int>(CVPixelBufferGetBytesPerRowOfPlane(buffer, i));
    }
    sws_scale(scaler.get(), frame->data, frame->linesize, 0, frame->height, planes.data(),
              strides.data());
    CVPixelBufferUnlockBaseAddress(buffer, 0);
    return result;
  }

  void rewind_to(std::int64_t lookup) {
    const AVIndexEntry* first = avformat_index_get_entry(stream, 0);
    if (first) lookup = std::max(lookup, first->timestamp);
    avformat_seek_file(input.get(), stream->index, INT64_MIN, lookup, lookup, 0);
    avcodec_flush_buffers(decoder.get());
    at_end = false;
  }
};

VideoDecoder::VideoDecoder(const std::filesystem::path& path) : state_(std::make_unique<State>()) {
  State& s = *state_;
  s.input = open(path);
  s.stream = video_stream(*s.input);
  if (!s.stream) throw MediaError("the file has no video");
  for (unsigned i = 0; i < s.input->nb_streams; ++i) {
    if (s.input->streams[i] != s.stream) s.input->streams[i]->discard = AVDISCARD_ALL;
  }
  s.packet.reset(allocated(av_packet_alloc()));
  s.frame.reset(allocated(av_frame_alloc()));
  s.origin = av_rescale_q(av::origin(*s.input), AV_TIME_BASE_Q, s.stream->time_base);
  const AVIndexEntry* first = avformat_index_get_entry(s.stream, 0);
  if (first && s.stream->start_time != AV_NOPTS_VALUE) {
    s.reorder = std::max<std::int64_t>(0, s.stream->start_time - first->timestamp);
  }

  // Whether the hardware takes the file only shows when it decodes a frame.
  try {
    s.decoder = open_decoder(*s.stream, true);
    s.hardware = s.receive() && s.frame->format == AV_PIX_FMT_VIDEOTOOLBOX;
  } catch (const MediaError&) {
    s.hardware = false;
  }
  if (!s.hardware) s.decoder = open_decoder(*s.stream, false);
  av_frame_unref(s.frame.get());
  seek(0);
}

VideoDecoder::~VideoDecoder() = default;

void VideoDecoder::seek(std::int64_t us) { state_->rewind_to(state_->to_lookup(us)); }

std::optional<Picture> VideoDecoder::next() {
  State& s = *state_;
  while (s.receive()) {
    const std::int64_t time = s.frame->best_effort_timestamp;
    if (time == AV_NOPTS_VALUE) continue;
    Picture picture{.us = s.to_us(time), .pixels = s.pixels(), .colour = colour_of(*s.frame)};
    av_frame_unref(s.frame.get());
    return picture;
  }
  return std::nullopt;
}

std::optional<std::int64_t> VideoDecoder::key_frame_before(std::int64_t us) const {
  const State& s = *state_;
  const int index = av_index_search_timestamp(s.stream, s.to_lookup(us), AVSEEK_FLAG_BACKWARD);
  if (index < 0) return std::nullopt;
  return s.to_us(avformat_index_get_entry(s.stream, index)->timestamp + s.reorder);
}

int VideoDecoder::rotation() const { return av::rotation(*state_->stream); }
bool VideoDecoder::in_hardware() const { return state_->hardware; }

std::vector<std::int64_t> VideoDecoder::all_times(const std::filesystem::path& path) {
  const Input input = open(path);
  const AVStream* stream = video_stream(*input);
  if (!stream) throw MediaError("the file has no video");
  const std::int64_t origin = av_rescale_q(av::origin(*input), AV_TIME_BASE_Q, stream->time_base);
  std::vector<std::int64_t> times;
  const Packet packet(allocated(av_packet_alloc()));
  while (av_read_frame(input.get(), packet.get()) >= 0) {
    if (packet->stream_index == stream->index && packet->pts != AV_NOPTS_VALUE) {
      times.push_back(av_rescale_q(packet->pts - origin, stream->time_base, kMicroseconds));
    }
    av_packet_unref(packet.get());
  }
  std::ranges::sort(times);
  return times;
}

}  // namespace editor
