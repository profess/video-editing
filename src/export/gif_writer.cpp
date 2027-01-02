#include "export/gif_writer.hpp"

#include <algorithm>
#include <string>

#include "export/encoded_file.hpp"

extern "C" {
#include <libavfilter/avfilter.h>
#include <libavfilter/buffersink.h>
#include <libavfilter/buffersrc.h>
}

namespace editor {
namespace {

using namespace av;

using Graph = std::unique_ptr<AVFilterGraph, Freer<AVFilterGraph, avfilter_graph_free>>;

/// A palette for each picture. One for all would be half the size, but would keep every picture
/// in memory until the end.
constexpr const char* kColours =
    ",split[a][b];[a]palettegen=stats_mode=single[p];"
    "[b][p]paletteuse=new=1:dither=bayer:bayer_scale=3,buffersink@out";

}  // namespace

struct GifWriter::State {
  EncodedFile file;
  Size size;
  std::int64_t every = 0;
  std::int64_t frames = 0;  // of the project
  std::int64_t at = 0;
  Graph graph;
  AVFilterContext* in = nullptr;
  AVFilterContext* out = nullptr;
  Decoder codec;  // FFmpeg has one type for both
  AVStream* stream = nullptr;
  Frame made;

  void open_filters(int fps);
  void open_encoder(int fps);
  void write_made();
};

void GifWriter::State::open_filters(int fps) {
  graph.reset(allocated(avfilter_graph_alloc()));
  const std::string chain =
      "buffer@in=width=" + std::to_string(size.width) + ":height=" + std::to_string(size.height) +
      ":pix_fmt=rgb0:time_base=1/" + std::to_string(fps) + ":sar=1/1" + kColours;
  AVFilterInOut* inputs = nullptr;
  AVFilterInOut* outputs = nullptr;
  const int result = avfilter_graph_parse2(graph.get(), chain.c_str(), &inputs, &outputs);
  avfilter_inout_free(&inputs);
  avfilter_inout_free(&outputs);
  check(result, kWriteFailed);
  check(avfilter_graph_config(graph.get(), nullptr), kWriteFailed);
  in = avfilter_graph_get_filter(graph.get(), "buffer@in");
  out = avfilter_graph_get_filter(graph.get(), "buffersink@out");
  made.reset(allocated(av_frame_alloc()));
}

void GifWriter::State::open_encoder(int fps) {
  const AVCodec* found = EncodedFile::encoder("gif");
  codec.reset(allocated(avcodec_alloc_context3(found)));
  codec->width = size.width;
  codec->height = size.height;
  codec->pix_fmt = AV_PIX_FMT_PAL8;
  codec->time_base = {1, fps};
  codec->flags |= AV_CODEC_FLAG_FRAME_DURATION;  // or the last picture would have none
  check(avcodec_open2(codec.get(), found, nullptr), kWriteFailed);
  stream = &file.add_stream(*codec);
  file.begin("loop", "0");
}

/// The pictures that have their palette.
void GifWriter::State::write_made() {
  while (true) {
    const int result = av_buffersink_get_frame(out, made.get());
    if (result == AVERROR(EAGAIN) || result == AVERROR_EOF) return;
    check(result, kWriteFailed);
    made->pts = av_rescale_q(made->pts, av_buffersink_get_time_base(out), codec->time_base);
    made->duration = std::min(every, frames - made->pts);
    file.encode(*codec, *stream, made.get());
    av_frame_unref(made.get());
  }
}

GifWriter::GifWriter(const std::filesystem::path& path, Size size, int fps, std::int64_t frames)
    : state_(
          new State{.file = {path, "gif"}, .size = size, .every = every(fps), .frames = frames}) {
  state_->open_filters(fps);
  state_->open_encoder(fps);
}

GifWriter::~GifWriter() = default;

void GifWriter::add_picture(const std::uint8_t* rgba) {
  State& s = *state_;
  const Frame frame(allocated(av_frame_alloc()));
  frame->format = AV_PIX_FMT_RGB0;
  frame->width = s.size.width;
  frame->height = s.size.height;
  frame->sample_aspect_ratio = {1, 1};
  check(av_frame_get_buffer(frame.get(), 0), kWriteFailed);
  const std::ptrdiff_t row = std::ptrdiff_t{s.size.width} * 4;
  for (int y = 0; y < s.size.height; ++y) {
    std::copy_n(rgba + y * row, row, frame->data[0] + std::ptrdiff_t{y} * frame->linesize[0]);
  }
  frame->pts = s.at;
  frame->duration = s.every;
  s.at += s.every;
  check(av_buffersrc_add_frame(s.in, frame.get()), kWriteFailed);
  s.write_made();
}

void GifWriter::finish() {
  State& s = *state_;
  check(av_buffersrc_add_frame(s.in, nullptr), kWriteFailed);
  s.write_made();
  s.file.encode(*s.codec, *s.stream, nullptr);
  s.file.finish();
}

}  // namespace editor
