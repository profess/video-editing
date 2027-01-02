#include "analysis/sound_parts.hpp"

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <utility>

#include "media/media_file.hpp"

extern "C" {
#include <libavutil/frame.h>
}

namespace editor {
namespace {

constexpr Ms kPart = 60'000;
constexpr Ms kSearch = 15'000;        // on both sides of the mark
constexpr Ms kShortestRest = 30'000;  // a shorter one stays with the part before it
constexpr Ms kHalfWindow = 150;
constexpr Ms kStep = 20;
/// Timestamps of some formats are rounded, so smaller holes may not be real.
constexpr std::int64_t kSmallestHole = 20LL * kSamplesPerMs;

}  // namespace

Ms quietest_point(std::span<const float> samples, Ms start_ms, Ms mark_ms) {
  // Sums of squares up to each step. Exact: the samples are 16-bit numbers divided by 2^15.
  std::vector<double> sums = {0};
  double sum = 0;
  constexpr auto kStepSamples = static_cast<std::size_t>(kStep / 2 * kSamplesPerMs);  // 10 ms
  for (std::size_t i = 0; i + kStepSamples <= samples.size(); i += kStepSamples) {
    for (const float sample : samples.subspan(i, kStepSamples)) {
      sum += static_cast<double>(sample) * static_cast<double>(sample);
    }
    sums.push_back(sum);
  }
  const auto up_to = [&](Ms at) { return sums[static_cast<std::size_t>((at - start_ms) / 10)]; };
  const Ms end = start_ms + static_cast<Ms>(sums.size() - 1) * 10;

  Ms best = mark_ms;
  double least = -1;
  const auto look_at = [&](Ms middle) {
    if (middle - kHalfWindow < start_ms || middle + kHalfWindow > end) return;
    const double loudness = up_to(middle + kHalfWindow) - up_to(middle - kHalfWindow);
    if (least >= 0 && loudness >= least) return;
    least = loudness;
    best = middle;
  };
  for (Ms away = 0; away <= kSearch; away += kStep) {  // so the nearest of equal ones is first
    look_at(mark_ms - away);
    look_at(mark_ms + away);
  }
  return best;
}

void read_sound_parts(const std::filesystem::path& media, Ms from_ms, Ms duration_ms,
                      const std::function<void(SoundPart)>& on_part, const StopFlag* stop) {
  SoundPart part{.start_ms = from_ms};
  const auto cut_if_full = [&] {
    while (true) {
      const Ms mark = part.start_ms + kPart;
      const Ms read_up_to = part.start_ms + static_cast<Ms>(part.samples.size()) / kSamplesPerMs;
      if (duration_ms - mark < kShortestRest || read_up_to < mark + kSearch + kHalfWindow) return;
      const Ms cut = quietest_point(part.samples, part.start_ms, mark);
      const auto kept =
          part.samples.begin() + static_cast<std::ptrdiff_t>((cut - part.start_ms) * kSamplesPerMs);
      SoundPart next{.start_ms = cut, .samples = {kept, part.samples.end()}};
      part.samples.erase(kept, part.samples.end());
      on_part(std::exchange(part, std::move(next)));
      throw_if_stopped(stop);
    }
  };
  bool begun = false;
  // `async=1` fills the holes, so a sample's position gives its time.
  run_filters(media, MediaKind::audio,
              "aresample=16000:async=1,"
              "aformat=sample_fmts=s16:sample_rates=16000:channel_layouts=mono",
              [&](const AVFrame& frame, std::int64_t) {
                // The sound can begin after `from_ms`: by a little after seeking, or because of a
                // hole.
                const std::int64_t missing = frame.pts - part.start_ms * kSamplesPerMs -
                                             static_cast<std::int64_t>(part.samples.size());
                if (missing > (begun ? kSmallestHole : 0)) {
                  part.samples.resize(part.samples.size() + static_cast<std::size_t>(missing));
                }
                begun = true;
                const auto* data = reinterpret_cast<const std::int16_t*>(frame.data[0]);
                for (int i = 0; i < frame.nb_samples; ++i) {
                  part.samples.push_back(static_cast<float>(data[i]) / 32768.0F);
                }
                cut_if_full();
                return !is_stopped(stop);
              },
              {.start_ms = from_ms});
  throw_if_stopped(stop);
  if (!part.samples.empty()) on_part(std::move(part));
  throw_if_stopped(stop);
}

}  // namespace editor
