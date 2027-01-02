#include "media/frames.hpp"

#include <CoreVideo/CoreVideo.h>

#include <algorithm>
#include <memory>

#include "media/media_file.hpp"
#include "media/still.hpp"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libswscale/swscale.h>
}

namespace editor {
namespace {

constexpr int kQuality = 5;  // the ffmpeg tool's `-q:v 5`

std::string encode_jpeg(const AVFrame& picture) {
  const auto free_context = [](AVCodecContext* context) { avcodec_free_context(&context); };
  const auto free_packet = [](AVPacket* packet) { av_packet_free(&packet); };
  const auto free_frame = [](AVFrame* frame) { av_frame_free(&frame); };
  const AVCodec* codec = avcodec_find_encoder(AV_CODEC_ID_MJPEG);
  const std::unique_ptr<AVCodecContext, decltype(free_context)> encoder(
      avcodec_alloc_context3(codec));
  const std::unique_ptr<AVPacket, decltype(free_packet)> packet(av_packet_alloc());
  const std::unique_ptr<AVFrame, decltype(free_frame)> frame(av_frame_clone(&picture));
  if (!encoder || !packet || !frame) throw std::bad_alloc();
  encoder->width = frame->width;
  encoder->height = frame->height;
  encoder->pix_fmt = static_cast<AVPixelFormat>(frame->format);
  encoder->color_range = AVCOL_RANGE_JPEG;
  encoder->time_base = {1, 1};
  encoder->flags |= AV_CODEC_FLAG_QSCALE;
  encoder->global_quality = kQuality * FF_QP2LAMBDA;
  frame->quality = encoder->global_quality;
  frame->pict_type = AV_PICTURE_TYPE_NONE;
  frame->pts = 0;
  if (avcodec_open2(encoder.get(), codec, nullptr) < 0 ||
      avcodec_send_frame(encoder.get(), frame.get()) < 0 ||
      avcodec_send_frame(encoder.get(), nullptr) < 0 ||
      avcodec_receive_packet(encoder.get(), packet.get()) < 0) {
    throw MediaError("cannot write a JPEG");
  }
  return {reinterpret_cast<const char*>(packet->data), static_cast<std::size_t>(packet->size)};
}

constexpr int kWidth = 384;
constexpr int kBehind = 128;  // grey, behind transparent parts

std::string grab_still(const std::filesystem::path& path, const StillSize& size) {
  // So that the shown width is read at least that large, also of a tall picture.
  const int longest = std::clamp(kWidth * size.height / size.width + 1, kWidth, kStillLongest);
  const auto pixels = read_still(path, longest);
  const auto free_frame = [](AVFrame* frame) { av_frame_free(&frame); };
  const std::unique_ptr<AVFrame, decltype(free_frame)> picture(av_frame_alloc());
  if (!picture) throw std::bad_alloc();
  const auto width = static_cast<int>(CVPixelBufferGetWidth(pixels.get()));
  const auto height = static_cast<int>(CVPixelBufferGetHeight(pixels.get()));
  picture->format = AV_PIX_FMT_YUV420P;
  picture->color_range = AVCOL_RANGE_JPEG;
  picture->width = kWidth;
  picture->height = std::max(2, (kWidth * height / width + 1) / 2 * 2);
  if (av_frame_get_buffer(picture.get(), 0) < 0) throw std::bad_alloc();

  const std::unique_ptr<SwsContext, decltype(&sws_freeContext)> scaler(
      sws_getContext(width, height, AV_PIX_FMT_BGR0, picture->width, picture->height,
                     AV_PIX_FMT_YUV420P, SWS_BICUBIC, nullptr, nullptr, nullptr),
      sws_freeContext);
  if (!scaler) throw MediaError("cannot write a JPEG");
  const int* matrix = sws_getCoefficients(SWS_CS_ITU601);
  sws_setColorspaceDetails(scaler.get(), matrix, 1, matrix, 1, 0, 1 << 16, 1 << 16);
  CVPixelBufferLockBaseAddress(pixels.get(), 0);
  auto* bytes = static_cast<std::uint8_t*>(CVPixelBufferGetBaseAddress(pixels.get()));
  const auto row = static_cast<int>(CVPixelBufferGetBytesPerRow(pixels.get()));
  for (std::ptrdiff_t y = 0; y < height; ++y) {
    for (std::ptrdiff_t x = 0; x < width; ++x) {
      std::uint8_t* pixel = bytes + y * row + 4 * x;
      const int behind = (255 - pixel[3]) * kBehind / 255;
      for (int i = 0; i < 3; ++i) pixel[i] = static_cast<std::uint8_t>(pixel[i] + behind);
    }
  }
  sws_scale(scaler.get(), &bytes, &row, 0, height, picture->data, picture->linesize);
  CVPixelBufferUnlockBaseAddress(pixels.get(), 0);
  return encode_jpeg(*picture);
}

}  // namespace

std::string grab_frame(const std::filesystem::path& path, Ms source_ms) {
  std::string jpeg;
  try {
    if (const auto still = still_size(path)) return grab_still(path, *still);
    run_filters(path, MediaKind::video, "scale=384:-2:out_range=full,format=yuv420p",
                [&](const AVFrame& frame, std::int64_t) {
                  jpeg = encode_jpeg(frame);
                  return false;
                },
                {.start_ms = source_ms});
  } catch (const MediaError& error) {
    throw FrameUnavailable(error.what());
  }
  if (jpeg.empty()) throw FrameUnavailable("no frame at " + std::to_string(source_ms) + " ms");
  return jpeg;
}

std::string AssetFrames::frame(const std::string& asset_id, Ms source_ms) {
  const auto file = files_.find(asset_id);
  if (file == files_.end()) throw FrameUnavailable("no file for asset " + asset_id);
  return grab_frame(file->second, source_ms);
}

}  // namespace editor
