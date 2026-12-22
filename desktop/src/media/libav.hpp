// Shared pieces for reading files with FFmpeg's libraries. Only for `media/` and `engine/`.
#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <new>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
}

namespace editor::av {

template <class T, void (*Free)(T**)>
struct Freer {
  void operator()(T* object) const { Free(&object); }
};
using Input = std::unique_ptr<AVFormatContext, Freer<AVFormatContext, avformat_close_input>>;
using Decoder = std::unique_ptr<AVCodecContext, Freer<AVCodecContext, avcodec_free_context>>;
using Frame = std::unique_ptr<AVFrame, Freer<AVFrame, av_frame_free>>;
using Packet = std::unique_ptr<AVPacket, Freer<AVPacket, av_packet_free>>;

/// Throws MediaError with FFmpeg's reason if `result` is an error, else returns it.
int check(int result, const char* what);

template <class T>
T* allocated(T* object) {
  if (!object) throw std::bad_alloc();
  return object;
}

Input open(const std::filesystem::path& path);

/// The first real video stream; cover art doesn't count. Null if there is none.
AVStream* video_stream(const AVFormatContext& input);
AVStream* audio_stream(AVFormatContext& input);

/// Degrees the picture must be turned clockwise to be upright: 0, 90, 180 or 270.
int rotation(const AVStream& stream);

/// The time the file starts at, in AV_TIME_BASE units. All our times count from there.
std::int64_t origin(const AVFormatContext& input);

}  // namespace editor::av
