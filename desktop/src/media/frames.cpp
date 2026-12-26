#include "media/frames.hpp"

#include <memory>

#include "media/media_file.hpp"

extern "C" {
#include <libavcodec/avcodec.h>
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

}  // namespace

std::string grab_frame(const std::filesystem::path& path, Ms source_ms) {
  std::string jpeg;
  try {
    run_filters(path, MediaKind::video, "scale=384:-2:out_range=full,format=yuv420p",
                [&](const AVFrame& frame) {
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
