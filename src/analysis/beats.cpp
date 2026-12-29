#include "analysis/beats.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstddef>
#include <new>
#include <numbers>
#include <numeric>
#include <span>
#include <utility>

#include "analysis/sound_parts.hpp"

extern "C" {
#include <libavutil/tx.h>
}

namespace editor {
namespace {

constexpr std::size_t kHop = 160;  // samples: 10 ms
constexpr Ms kHopMs = 10;
constexpr std::size_t kWindow = 512;
constexpr std::size_t kBins = kWindow / 2 + 1;
constexpr double kHzPerBin = static_cast<double>(kSoundRate) / kWindow;
constexpr std::size_t kBands = 40;

/// Turns samples into onsets, one part of the sound after the other.
class OnsetMaker {
 public:
  OnsetMaker() {
    const float scale = 1;
    if (av_tx_init(&context_, &transform_, AV_TX_FLOAT_RDFT, 0, kWindow, &scale, AV_TX_UNALIGNED) <
        0) {
      throw std::bad_alloc();
    }
    for (std::size_t i = 0; i < kWindow; ++i) {
      window_[i] = static_cast<float>(
          0.5 - 0.5 * std::cos(2 * std::numbers::pi * static_cast<double>(i) / kWindow));
    }
    const auto mel = [](double hz) { return 2595 * std::log10(1 + hz / 700); };
    const double low = mel(30);
    const double step = (mel(8000) - low) / (kBands + 1);
    const auto edge = [&](std::size_t i) {
      return 700 * (std::pow(10, (low + step * static_cast<double>(i)) / 2595) - 1);
    };
    for (std::size_t band = 0; band < kBands; ++band) {
      const double from = edge(band);
      const double middle = edge(band + 1);
      const double to = edge(band + 2);
      for (std::size_t bin = 0; bin < kBins; ++bin) {
        const double hz = static_cast<double>(bin) * kHzPerBin;
        weights_[band][bin] =
            std::max(0.0, std::min((hz - from) / (middle - from), (to - hz) / (to - middle)));
      }
    }
  }
  ~OnsetMaker() { av_tx_uninit(&context_); }
  OnsetMaker(const OnsetMaker&) = delete;
  OnsetMaker& operator=(const OnsetMaker&) = delete;

  void add(std::span<const float> samples) {
    samples_ += samples.size();
    waiting_.insert(waiting_.end(), samples.begin(), samples.end());
    std::size_t at = 0;
    for (; at + kWindow <= waiting_.size(); at += kHop) listen(&waiting_[at]);
    waiting_.erase(waiting_.begin(), waiting_.begin() + static_cast<std::ptrdiff_t>(at));
  }

  Onsets finish() {
    if (samples_ == 0) return {};
    const std::size_t frames = samples_ / kHop + 1;
    waiting_.resize(waiting_.size() + kWindow + kHop);
    for (std::size_t at = 0; onsets_.all.size() < frames; at += kHop) listen(&waiting_[at]);
    return std::move(onsets_);
  }

 private:
  /// Adds the onset of one window.
  void listen(const float* samples) {
    std::array<float, kWindow> input;
    for (std::size_t i = 0; i < kWindow; ++i) input[i] = samples[i] * window_[i];
    std::array<std::complex<float>, kBins> output;
    transform_(context_, output.data(), input.data(), sizeof(float));
    std::array<double, kBins> loud;
    std::ranges::transform(output, loud.begin(), [](const auto& bin) { return std::abs(bin); });

    double rise = 0;
    for (std::size_t band = 0; band < kBands; ++band) {
      const double now =
          std::log1p(std::inner_product(loud.begin(), loud.end(), weights_[band].begin(), 0.0));
      rise += std::max(now - std::exchange(before_[band], now), 0.0);
    }
    onsets_.all.push_back(rise / kBands);

    constexpr std::size_t kFirst = 1;  // 31 Hz
    constexpr std::size_t kEnd = 5;    // 125 Hz is the last
    const double sum = std::accumulate(loud.begin() + kFirst, loud.begin() + kEnd, 0.0);
    const double now = std::log1p(sum / (kEnd - kFirst));
    onsets_.bass.push_back(std::max(now - std::exchange(bass_before_, now), 0.0));
  }

  AVTXContext* context_ = nullptr;
  av_tx_fn transform_ = nullptr;
  std::array<float, kWindow> window_{};
  std::array<std::array<double, kBins>, kBands> weights_{};
  std::array<double, kBands> before_{};
  double bass_before_ = 0;
  std::vector<float> waiting_ = std::vector<float>(kWindow / 2);  // so that windows are centred
  std::size_t samples_ = 0;
  Onsets onsets_;
};

double mean_of(const std::vector<double>& values) {
  return std::accumulate(values.begin(), values.end(), 0.0) / static_cast<double>(values.size());
}

double deviation_of(const std::vector<double>& values) {
  const double mean = mean_of(values);
  double sum = 0;
  for (const double value : values) sum += (value - mean) * (value - mean);
  return std::sqrt(sum / static_cast<double>(values.size()));
}

/// The time between two beats, in frames.
int find_period(const std::vector<double>& onset) {
  constexpr int kShortest = 30;
  constexpr int kLongest = 120;
  constexpr double kUsual = 50;  // 120 BPM
  constexpr int kBeats = 4;
  // How much the song is like itself a while later.
  const double mean = mean_of(onset);
  std::vector<double> alike(kBeats * kLongest + kBeats / 2 + 1);
  for (std::size_t lag = kShortest; lag < std::min(alike.size(), onset.size()); ++lag) {
    for (std::size_t t = lag; t < onset.size(); ++t) {
      alike[lag] += (onset[t] - mean) * (onset[t - lag] - mean);
    }
  }
  int best = 0;
  double most = 0;
  for (int period = kShortest; period <= kLongest; ++period) {
    // Over one beat alone, 1.5 beats can look as good. Over four, only the right tempo does.
    double sum = 0;
    for (int beats = 1; beats <= kBeats; ++beats) {
      const auto middle = alike.begin() + static_cast<std::ptrdiff_t>(beats) * period;
      sum += *std::max_element(middle - beats / 2, middle + beats / 2 + 1);
    }
    const double octaves = std::log2(period / kUsual);
    const double score = sum * std::exp(-0.5 * octaves * octaves);
    if (best == 0 || score > most) {
      best = period;
      most = score;
    }
  }
  return best;
}

/// The frames with a beat: many onsets, and close to `period` apart.
std::vector<int> find_beats(const std::vector<double>& onset, int period) {
  constexpr double kSteadiness = 300;  // lower lets it change between beat and off-beat
  const int count = static_cast<int>(onset.size());
  const double deviation = deviation_of(onset);
  std::vector<double> bump(static_cast<std::size_t>(period) + 1);
  for (int k = 0; k <= period; ++k) {
    bump[static_cast<std::size_t>(k)] = std::exp(-0.5 * std::pow(32.0 * k / period, 2));
  }
  std::vector<double> score(onset.size());
  for (int t = 0; t < count; ++t) {
    for (int k = std::max(-period, -t); k <= std::min(period, count - 1 - t); ++k) {
      score[static_cast<std::size_t>(t)] += onset[static_cast<std::size_t>(t + k)] / deviation *
                                            bump[static_cast<std::size_t>(std::abs(k))];
    }
  }
  const int nearest = (period + 1) / 2;
  std::vector<double> cost;
  for (int back = nearest; back <= 2 * period; ++back) {
    cost.push_back(kSteadiness * std::pow(std::log(static_cast<double>(back) / period), 2));
  }
  std::vector<int> before(onset.size(), -1);
  for (int t = nearest; t < count; ++t) {
    double best = 0;
    for (int back = nearest; back <= std::min(2 * period, t); ++back) {
      const double value = score[static_cast<std::size_t>(t - back)] -
                           cost[static_cast<std::size_t>(back - nearest)];
      if (value <= best) continue;
      best = value;
      before[static_cast<std::size_t>(t)] = t - back;
    }
    score[static_cast<std::size_t>(t)] += best;
  }
  const auto last = std::max_element(score.begin() + std::max(count - 2 * period, 0), score.end());
  std::vector<int> beats;
  for (int t = static_cast<int>(last - score.begin()); t >= 0;
       t = before[static_cast<std::size_t>(t)]) {
    beats.push_back(t);
  }
  std::ranges::reverse(beats);
  return beats;
}

}  // namespace

BeatsData track_beats(const Onsets& onsets) {
  constexpr int kWeakest = 5;
  constexpr int kAround = 3;  // frames
  std::vector<double> onset = onsets.all;
  if (onset.empty() || std::ranges::max(onset) <= 0) return {};
  if (const double bass = deviation_of(onsets.bass); bass > 0) {
    const double weight = deviation_of(onsets.all) / bass;
    for (std::size_t t = 0; t < onset.size(); ++t) onset[t] += weight * onsets.bass[t];
  }
  const int period = find_period(onset);
  BeatsData data{.bpm = static_cast<int>(std::lround(60'000.0 / kHopMs / period))};
  const double loudest = std::ranges::max(onset);
  for (const int beat : find_beats(onset, period)) {
    const auto from = onset.begin() + std::max(beat - kAround, 0);
    const auto to =
        onset.begin() + std::min<int>(beat + kAround + 1, static_cast<int>(onset.size()));
    const int strength = static_cast<int>(std::lround(100 * *std::max_element(from, to) / loudest));
    if (strength >= kWeakest) data.beats.push_back({beat * kHopMs, strength});
  }
  return data;
}

BeatsData detect_beats(const std::filesystem::path& path, Ms duration_ms,
                       const std::function<void(Ms)>& on_position, const StopFlag* stop) {
  OnsetMaker maker;
  read_sound_parts(
      path, 0, duration_ms,
      [&](const SoundPart& part) {
        maker.add(part.samples);
        const Ms end = part.start_ms + static_cast<Ms>(part.samples.size()) / kSamplesPerMs;
        if (on_position) on_position(end);
      },
      stop);
  BeatsData data = track_beats(maker.finish());
  std::erase_if(data.beats, [&](const Beat& beat) { return beat.at_ms >= duration_ms; });
  return data;
}

}  // namespace editor
