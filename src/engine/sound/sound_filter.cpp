#include "engine/sound/sound_filter.hpp"

#include <xlocale.h>

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>
#include <vector>

#include "media/libav.hpp"
#include "media/media_file.hpp"

extern "C" {
#include <libavfilter/avfilter.h>
#include <libavfilter/buffersink.h>
#include <libavfilter/buffersrc.h>
}

namespace editor {
namespace {

using av::allocated;
using av::check;

constexpr int kRate = 48'000;
constexpr int kChannels = 2;
constexpr int kBlock = 1024;
constexpr const char* kWhat = "cannot process the sound";

/// While it lives, this thread reads and writes numbers with a point. FFmpeg follows the
/// language of the process, which Qt sets.
class PlainNumbers {
 public:
  PlainNumbers()
      : plain_(newlocale(LC_NUMERIC_MASK, "C", nullptr)),
        before_(plain_ ? uselocale(plain_) : nullptr) {}
  ~PlainNumbers() {
    if (!plain_) return;
    uselocale(before_);
    freelocale(plain_);
  }
  PlainNumbers(const PlainNumbers&) = delete;
  PlainNumbers& operator=(const PlainNumbers&) = delete;

 private:
  locale_t plain_;
  locale_t before_;
};

}  // namespace

/// The filters, and what has come out of them and wasn't read yet.
struct SoundFilter::Graph {
  using Owner = std::unique_ptr<AVFilterGraph, av::Freer<AVFilterGraph, avfilter_graph_free>>;

  Owner graph{allocated(avfilter_graph_alloc())};
  AVFilterContext* in = nullptr;
  AVFilterContext* out = nullptr;
  av::Frame block{allocated(av_frame_alloc())};
  av::Frame result{allocated(av_frame_alloc())};
  std::int64_t fed = 0;
  /// How much of what comes out next is thrown away.
  std::int64_t skip = 0;
  std::vector<float> ready;
  std::size_t taken = 0;

  explicit Graph(const std::string& filters) {
    const PlainNumbers plain;
    graph->nb_threads = 1;
    check(avfilter_graph_create_filter(
              &in, avfilter_get_by_name("abuffer"), "in",
              "sample_rate=48000:sample_fmt=flt:channel_layout=stereo:time_base=1/48000", nullptr,
              graph.get()),
          kWhat);
    check(avfilter_graph_create_filter(&out, avfilter_get_by_name("abuffersink"), "out", nullptr,
                                       nullptr, graph.get()),
          kWhat);
    using Ends = std::unique_ptr<AVFilterInOut, av::Freer<AVFilterInOut, avfilter_inout_free>>;
    const auto end = [](const char* name, AVFilterContext* filter) {
      AVFilterInOut* made = allocated(avfilter_inout_alloc());
      made->name = allocated(av_strdup(name));
      made->filter_ctx = filter;
      return made;
    };
    Ends outputs(end("in", in));
    Ends inputs(end("out", out));
    const std::string description =
        (filters.empty() ? "" : filters + ",") +
        "aformat=sample_fmts=flt:channel_layouts=stereo:sample_rates=48000";
    AVFilterInOut* open_inputs = inputs.release();
    AVFilterInOut* open_outputs = outputs.release();
    const int parsed = avfilter_graph_parse_ptr(graph.get(), description.c_str(), &open_inputs,
                                                &open_outputs, nullptr);
    inputs.reset(open_inputs);
    outputs.reset(open_outputs);
    check(parsed, kWhat);
    check(avfilter_graph_config(graph.get(), nullptr), kWhat);
  }

  /// Passes the next block of the source on and keeps what comes out.
  void feed(const SoundSource& source, std::int64_t from) {
    block->format = AV_SAMPLE_FMT_FLT;
    block->sample_rate = kRate;
    block->nb_samples = kBlock;
    av_channel_layout_default(&block->ch_layout, kChannels);
    check(av_frame_get_buffer(block.get(), 0), kWhat);
    source(from + fed, reinterpret_cast<float*>(block->data[0]), kBlock);
    block->pts = fed;
    fed += kBlock;
    const int added = av_buffersrc_add_frame(in, block.get());
    av_frame_unref(block.get());
    check(added, kWhat);
    while (true) {
      const int got = av_buffersink_get_frame(out, result.get());
      if (got == AVERROR(EAGAIN)) return;
      check(got, kWhat);
      const auto* samples = reinterpret_cast<const float*>(result->data[0]);
      const std::int64_t skipped = std::min<std::int64_t>(skip, result->nb_samples);
      skip -= skipped;
      ready.insert(ready.end(), samples + skipped * kChannels,
                   samples + std::int64_t{result->nb_samples} * kChannels);
      av_frame_unref(result.get());
    }
  }
};

SoundFilter::SoundFilter(SoundChain chain, double rate, SoundSource source)
    : chain_(std::move(chain)),
      rate_(rate),
      source_(std::move(source)),
      graph_(std::make_unique<Graph>(chain_.filters)) {}

SoundFilter::~SoundFilter() = default;

void SoundFilter::read(std::int64_t from, float* out, std::int64_t frames) {
  if (!started_ || from != next_) {
    // The first one was made by the constructor, which says whether the filters are possible.
    if (graph_->fed > 0) graph_ = std::make_unique<Graph>(chain_.filters);
    graph_->skip = chain_.run_in + chain_.delay;
    start_ = std::llround(static_cast<double>(from - chain_.run_in) * rate_);
    started_ = true;
  }
  Graph& graph = *graph_;
  const auto wanted = static_cast<std::size_t>(frames * kChannels);
  while (graph.ready.size() - graph.taken < wanted) graph.feed(source_, start_);
  std::copy_n(graph.ready.data() + graph.taken, wanted, out);
  graph.taken += wanted;
  if (graph.taken == graph.ready.size() || graph.taken > std::size_t{1} << 16) {
    graph.ready.erase(graph.ready.begin(),
                      graph.ready.begin() + static_cast<std::ptrdiff_t>(graph.taken));
    graph.taken = 0;
  }
  next_ = from + frames;
}

}  // namespace editor
