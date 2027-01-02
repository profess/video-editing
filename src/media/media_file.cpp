#include "media/media_file.hpp"

#include <cmath>
#include <cstdlib>
#include <memory>
#include <optional>

#include "document/timeline.hpp"
#include "media/libav.hpp"
#include "media/still.hpp"

extern "C" {
#include <libavfilter/avfilter.h>
#include <libavfilter/buffersink.h>
#include <libavfilter/buffersrc.h>
#include <libavutil/channel_layout.h>
}

namespace editor {
namespace {

using namespace av;

using Graph = std::unique_ptr<AVFilterGraph, Freer<AVFilterGraph, avfilter_graph_free>>;
using Endpoints = std::unique_ptr<AVFilterInOut, Freer<AVFilterInOut, avfilter_inout_free>>;

const char* upright_filter(int degrees) {
  switch (degrees) {
    case 90:
      return "transpose=clock,";
    case 180:
      return "hflip,vflip,";
    case 270:
      return "transpose=cclock,";
    default:
      return "";
  }
}

Decoder open_decoder(const AVStream& stream, bool keyframes_only) {
  const AVCodec* codec = avcodec_find_decoder(stream.codecpar->codec_id);
  if (!codec) throw MediaError("the file's format is not supported");
  Decoder decoder(allocated(avcodec_alloc_context3(codec)));
  check(avcodec_parameters_to_context(decoder.get(), stream.codecpar), "cannot decode the file");
  decoder->pkt_timebase = stream.time_base;
  decoder->thread_count = 0;  // as many as there are cores
  if (keyframes_only) decoder->skip_frame = AVDISCARD_NONKEY;
  check(avcodec_open2(decoder.get(), codec, nullptr), "cannot decode the file");
  return decoder;
}

/// One filter chain, built for the format of the frames it gets.
class Filters {
 public:
  Filters(const AVFrame& first, AVRational time_base, const std::string& description)
      : graph_(allocated(avfilter_graph_alloc())),
        format_(first.format),
        width_(first.width),
        height_(first.height),
        sample_rate_(first.sample_rate),
        channels_(first.ch_layout.nb_channels) {
    const bool audio = first.sample_rate > 0;
    source_ = allocated(avfilter_graph_alloc_filter(
        graph_.get(), avfilter_get_by_name(audio ? "abuffer" : "buffer"), "in"));
    std::unique_ptr<AVBufferSrcParameters, decltype(&av_free)> parameters(
        allocated(av_buffersrc_parameters_alloc()), av_free);
    parameters->format = first.format;
    parameters->time_base = time_base;
    if (audio) {
      parameters->sample_rate = first.sample_rate;
      check(av_channel_layout_copy(&parameters->ch_layout, &first.ch_layout), kWhat);
    } else {
      parameters->width = first.width;
      parameters->height = first.height;
      parameters->sample_aspect_ratio = first.sample_aspect_ratio;
      parameters->color_space = first.colorspace;
      parameters->color_range = first.color_range;
    }
    const int set = av_buffersrc_parameters_set(source_, parameters.get());
    av_channel_layout_uninit(&parameters->ch_layout);
    check(set, kWhat);
    check(avfilter_init_str(source_, nullptr), kWhat);
    check(avfilter_graph_create_filter(&sink_,
                                       avfilter_get_by_name(audio ? "abuffersink" : "buffersink"),
                                       "out", nullptr, nullptr, graph_.get()),
          kWhat);

    Endpoints outputs(endpoint("in", source_));
    Endpoints inputs(endpoint("out", sink_));
    AVFilterInOut* open_inputs = inputs.release();
    AVFilterInOut* open_outputs = outputs.release();
    const int parsed = avfilter_graph_parse_ptr(graph_.get(), description.c_str(), &open_inputs,
                                                &open_outputs, nullptr);
    inputs.reset(open_inputs);
    outputs.reset(open_outputs);
    check(parsed, kWhat);
    check(avfilter_graph_config(graph_.get(), nullptr), kWhat);
  }

  bool accepts(const AVFrame& frame) const {
    return frame.format == format_ && frame.width == width_ && frame.height == height_ &&
           frame.sample_rate == sample_rate_ && frame.ch_layout.nb_channels == channels_;
  }

  /// Passes a frame, or null at the end, and hands out what comes back. False to stop.
  bool push(AVFrame* frame, const FrameSink& sink) {
    check(av_buffersrc_add_frame(source_, frame), kWhat);
    const Frame out(allocated(av_frame_alloc()));
    while (true) {
      const int result = av_buffersink_get_frame(sink_, out.get());
      if (result == AVERROR(EAGAIN) || result == AVERROR_EOF) return true;
      check(result, kWhat);
      // Filters can change the time base.
      const std::int64_t us =
          out->pts == AV_NOPTS_VALUE
              ? 0
              : av_rescale_q(out->pts, av_buffersink_get_time_base(sink_), {1, 1'000'000});
      const bool go_on = sink(*out, us);
      av_frame_unref(out.get());
      if (!go_on) return false;
    }
  }

 private:
  static constexpr const char* kWhat = "cannot process the file";

  static AVFilterInOut* endpoint(const char* name, AVFilterContext* filter) {
    AVFilterInOut* end = allocated(avfilter_inout_alloc());
    end->name = av_strdup(name);
    end->filter_ctx = filter;
    end->pad_idx = 0;
    end->next = nullptr;
    return end;
  }

  Graph graph_;
  AVFilterContext* source_ = nullptr;
  AVFilterContext* sink_ = nullptr;
  int format_, width_, height_, sample_rate_, channels_;
};

/// Moves the reading position to a keyframe at or before `at`, in AV_TIME_BASE units. If the file
/// can't seek, reading simply starts at the beginning.
void seek(AVFormatContext& input, std::int64_t at) {
  // Some formats seek by decoding time, which runs a few frames ahead of the shown time.
  at -= 3 * AV_TIME_BASE / 23;
  avformat_seek_file(&input, -1, INT64_MIN, at, at, 0);
}

}  // namespace

MediaFacts probe(const std::filesystem::path& path) {
  if (const auto still = probe_still(path)) {
    return {.duration_ms = kStillLengthMs,
            .width = still->width,
            .height = still->height,
            .fps_num = 1,
            .fps_den = 1,
            .has_video = true,
            .is_still = true,
            .transparent_permille = still->transparent_permille};
  }
  const Input input = open(path);
  const AVStream* video = video_stream(*input);
  MediaFacts facts{.has_audio = audio_stream(*input) != nullptr, .has_video = video != nullptr};
  if (!facts.has_audio && !video) throw MediaError("the file has no video or audio");

  double seconds = 0;
  if (input->duration != AV_NOPTS_VALUE) {
    seconds = static_cast<double>(input->duration) / AV_TIME_BASE;
  } else if (video && video->duration != AV_NOPTS_VALUE) {
    seconds = static_cast<double>(video->duration) * av_q2d(video->time_base);
  }
  facts.duration_ms = static_cast<Ms>(std::floor(seconds * 1000));
  if (facts.duration_ms <= 0) throw MediaError("the file has no duration");
  if (!video) return facts;

  facts.width = video->codecpar->width;
  facts.height = video->codecpar->height;
  if (facts.width <= 0 || facts.height <= 0) throw MediaError("the video has no dimensions");
  if (rotation(*video) % 180 != 0) std::swap(facts.width, facts.height);
  AVRational rate = video->avg_frame_rate;
  if (rate.num <= 0 || rate.den <= 0) rate = video->r_frame_rate;
  if (rate.num <= 0 || rate.den <= 0) throw MediaError("the video has no frame rate");
  facts.fps_num = rate.num;
  facts.fps_den = rate.den;
  return facts;
}

Ms run_filters(const std::filesystem::path& path, MediaKind kind, const std::string& filters,
               const FrameSink& sink, const ReadRange& range) {
  const bool audio = kind == MediaKind::audio;
  const Input input = open(path);
  AVStream* stream = audio ? audio_stream(*input) : video_stream(*input);
  if (!stream) throw MediaError(audio ? "the file has no audio" : "the file has no video");
  for (unsigned i = 0; i < input->nb_streams; ++i) {
    if (input->streams[i] != stream) input->streams[i]->discard = AVDISCARD_ALL;
  }
  if (range.keyframes_only) stream->discard = AVDISCARD_NONKEY;
  const Decoder decoder = open_decoder(*stream, range.keyframes_only);
  const std::string description = (audio ? "" : upright_filter(rotation(*stream))) + filters;

  // Files may start at a time other than 0.
  const std::int64_t origin = av::origin(*input);
  const std::int64_t from = origin + range.start_ms * (AV_TIME_BASE / 1000);
  if (range.start_ms > 0) seek(*input, from);

  std::optional<Filters> chain;
  AVRational time_base{};
  std::int64_t end = 0;  // of the last frame, in time_base units
  bool past_end = false;
  /// False to stop.
  const auto handle = [&](AVFrame& frame) {
    if (frame.best_effort_timestamp == AV_NOPTS_VALUE) return true;
    if (frame.best_effort_timestamp < av_rescale_q(from, AV_TIME_BASE_Q, stream->time_base)) {
      return true;  // before the start: only decoded because seeking lands on a keyframe
    }
    if (!chain || !chain->accepts(frame)) {
      if (chain && !chain->push(nullptr, sink)) return false;
      time_base = audio ? AVRational{1, frame.sample_rate} : stream->time_base;
      chain.emplace(frame, time_base, description);
    }
    frame.pts = av_rescale_q(frame.best_effort_timestamp, stream->time_base, time_base) -
                av_rescale_q(origin, AV_TIME_BASE_Q, time_base);
    end = frame.pts +
          (audio ? frame.nb_samples : av_rescale_q(frame.duration, stream->time_base, time_base));
    const Ms at = seconds_to_ms(static_cast<double>(frame.pts) * av_q2d(time_base));
    if (range.on_position) range.on_position(at);
    if (range.end_ms && at >= *range.end_ms) past_end = true;
    return chain->push(&frame, sink);
  };

  const Packet packet(allocated(av_packet_alloc()));
  const Frame frame(allocated(av_frame_alloc()));
  bool go_on = true;
  bool at_end = false;
  while (go_on && !past_end && !at_end) {
    at_end = av_read_frame(input.get(), packet.get()) < 0;
    if (!at_end && packet->stream_index != stream->index) {
      av_packet_unref(packet.get());
      continue;
    }
    // A damaged packet is skipped, as the ffmpeg tool does.
    avcodec_send_packet(decoder.get(), at_end ? nullptr : packet.get());
    av_packet_unref(packet.get());
    while (go_on && !past_end && avcodec_receive_frame(decoder.get(), frame.get()) >= 0) {
      go_on = handle(*frame);
      av_frame_unref(frame.get());
    }
  }
  if (go_on && chain) chain->push(nullptr, sink);
  return seconds_to_ms(static_cast<double>(end) *
                       av_q2d(time_base.den ? time_base : AV_TIME_BASE_Q));
}

const char* frame_metadata(const AVFrame& frame, const char* key) {
  const AVDictionaryEntry* entry = av_dict_get(frame.metadata, key, nullptr, 0);
  return entry ? entry->value : nullptr;
}

Ms seconds_to_ms(double seconds) { return static_cast<Ms>(std::nearbyint(seconds * 1000)); }

}  // namespace editor
