#include "engine/sound/line_stretch.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <utility>

namespace editor {
namespace {

constexpr std::int64_t kChannels = 2;
/// Half a grain, and how far apart they are: 20 ms.
constexpr std::int64_t kHalf = 960;
constexpr std::int64_t kGrain = 2 * kHalf;
/// How far a grain may be moved to fit: 10 ms.
constexpr std::int64_t kMove = 480;
constexpr std::int64_t kPerMs = kSampleRate / 1000;

/// How loud sample `i` of a grain is. Two neighbours add up to 1.
const std::array<float, kGrain>& fades() {
  static const auto all = [] {
    std::array<float, kGrain> result{};
    for (std::size_t i = 0; i < result.size(); ++i) {
      result[i] = static_cast<float>(
          0.5 - 0.5 * std::cos(2 * std::numbers::pi * static_cast<double>(i) / kGrain));
    }
    return result;
  }();
  return all;
}

/// The sum of products. In eight sums side by side, which the compiler turns into fast code.
double product(const float* a, const float* b, std::size_t count) {
  std::array<float, 8> sums{};
  std::size_t i = 0;
  for (; i + 8 <= count; i += 8) {
    for (std::size_t j = 0; j < 8; ++j) sums[j] += a[i + j] * b[i + j];
  }
  double sum = 0;
  for (; i < count; ++i) sum += static_cast<double>(a[i]) * b[i];
  for (const float part : sums) sum += part;
  return sum;
}

/// Both channels added, of `frames` samples.
std::vector<float> both_channels(const float* samples, std::int64_t frames) {
  std::vector<float> result(static_cast<std::size_t>(frames));
  for (std::size_t i = 0; i < result.size(); ++i) {
    result[i] = samples[i * 2] + samples[i * 2 + 1];
  }
  return result;
}

/// Where `part` continues `before` best. `part` may begin at each of its first `places` samples;
/// the first of them is a move by `first`.
std::int64_t best_place(const std::vector<float>& before, const std::vector<float>& part,
                        std::int64_t places, std::int64_t first) {
  const std::size_t count = before.size();
  const double energy_before = product(before.data(), before.data(), count);
  double energy = product(part.data(), part.data(), count);
  double best = 0;
  std::int64_t result = 0;
  for (std::int64_t place = 0; place < places; ++place) {
    const float* here = part.data() + place;
    const double move = std::abs(static_cast<double>(first + place)) / kMove;
    const double fits = product(before.data(), here, count) /
                            std::sqrt(energy_before * std::max(energy, 0.0) + 1e-9) -
                        0.1 * move;
    if (place == 0 || fits > best) {
      best = fits;
      result = place;
    }
    if (place + 1 == places) break;
    energy += static_cast<double>(here[count]) * here[count] - static_cast<double>(*here) * *here;
  }
  return result;
}

}  // namespace

LineStretch::LineStretch(std::vector<SoundLine> lines, SoundSource source)
    : lines_(std::move(lines)), source_(std::move(source)) {
  if (lines_.empty()) return;
  length_ = lines_.back().end_ms * kPerMs;
  low_ = high_ = lines_.front().source_ms * kPerMs;
  for (const SoundLine& line : lines_) {
    for (const Ms at : {line.source_ms, line.source_end_ms}) {
      low_ = std::min(low_, at * kPerMs);
      high_ = std::max(high_, at * kPerMs);
    }
  }
}

LineStretch::Grain LineStretch::grain(std::int64_t number, const Grain* before) const {
  const std::int64_t middle = number * kHalf;
  const std::int64_t start = middle - kHalf;
  // What of it is heard within the clip. The one after the last has nothing.
  const std::int64_t first = std::max<std::int64_t>(0, -start);
  const std::int64_t end = std::min(kGrain, length_ - start);
  if (first >= end) return {};
  const auto after = std::ranges::find_if(
      lines_, [&](const SoundLine& line) { return middle < line.end_ms * kPerMs; });
  const SoundLine& line = after == lines_.end() ? lines_.back() : *after;
  if (!line.heard) return {};

  Grain result;
  result.backwards = line.source_end_ms < line.source_ms;
  const std::int64_t forward = result.backwards ? -1 : 1;
  const double per_sample = static_cast<double>(line.source_end_ms - line.source_ms) /
                            static_cast<double>(line.end_ms - line.at_ms);
  const std::int64_t source_middle =
      std::llround(static_cast<double>(line.source_ms * kPerMs) +
                   static_cast<double>(middle - line.at_ms * kPerMs) * per_sample);
  // Sample i comes from `base + forward * (i + move)`.
  const std::int64_t base = source_middle - forward * kHalf - (result.backwards ? 1 : 0);

  // Nothing heard may come from outside of the range.
  const std::int64_t room_before = result.backwards ? base - (high_ - 1) : low_ - base;
  const std::int64_t room_after = result.backwards ? base - low_ : high_ - 1 - base;
  std::int64_t least = room_before - first;
  std::int64_t most = room_after - (end - 1);
  if (least > most) least = most = 0;  // too short: it breaks off
  const std::int64_t needed = std::clamp<std::int64_t>(0, least, most);
  const bool fits_to_one =
      before && !before->samples.empty() && before->backwards == result.backwards;
  if (fits_to_one) {
    least = std::max(least, needed - kMove);
    most = std::min(most, needed + kMove);
  } else {
    least = most = needed;
  }

  // All places at once, in the order they are played.
  const std::int64_t count = kGrain + most - least;
  std::vector<float> found(static_cast<std::size_t>(count * kChannels));
  const std::int64_t from = result.backwards ? base - least - (count - 1) : base + least;
  const std::int64_t inside = std::max(from, low_);
  const std::int64_t inside_end = std::min(from + count, high_);
  if (inside < inside_end) {
    source_(inside, found.data() + (inside - from) * kChannels, inside_end - inside);
  }
  if (result.backwards) {
    for (std::int64_t i = 0, j = count - 1; i < j; ++i, --j) {
      std::swap_ranges(found.begin() + i * kChannels, found.begin() + (i + 1) * kChannels,
                       found.begin() + j * kChannels);
    }
  }

  std::int64_t place = needed - least;
  const std::int64_t shared = std::min(end, kHalf);
  if (most > least) {
    const std::vector<float> tail =
        both_channels(before->samples.data() + kHalf * kChannels, shared);
    if (std::ranges::any_of(tail, [](float sample) { return sample != 0; })) {
      place = best_place(tail, both_channels(found.data(), shared + most - least), most - least + 1,
                         least);
    }
  }
  result.samples.assign(found.begin() + place * kChannels,
                        found.begin() + (place + kGrain) * kChannels);
  return result;
}

void LineStretch::start_at(std::int64_t number) {
  number_ = number - 1;
  next_ = grain(number, nullptr);
  step();
}

void LineStretch::step() {
  const Grain now = std::move(next_);
  ++number_;
  next_ = grain(number_ + 1, &now);
  between_.assign(static_cast<std::size_t>(kHalf * kChannels), 0.0F);
  const auto add = [&](const Grain& grain, std::int64_t from) {
    if (grain.samples.empty()) return;
    for (std::int64_t i = 0; i < kHalf * kChannels; ++i) {
      between_[static_cast<std::size_t>(i)] +=
          grain.samples[static_cast<std::size_t>(from * kChannels + i)] *
          fades()[static_cast<std::size_t>(from + i / kChannels)];
    }
  };
  add(now, kHalf);
  add(next_, 0);
}

void LineStretch::read(std::int64_t from, float* out, std::int64_t frames) {
  std::fill(out, out + frames * kChannels, 0.0F);
  const std::int64_t first = std::max<std::int64_t>(from, 0);
  const std::int64_t last = std::min(from + frames, length_);
  if (first >= last) return;
  if (first != position_) start_at(first / kHalf);
  for (std::int64_t at = first; at < last;) {
    if (at == (number_ + 1) * kHalf) step();
    const std::int64_t offset = at - number_ * kHalf;
    const std::int64_t count = std::min(kHalf - offset, last - at);
    std::copy_n(between_.begin() + offset * kChannels, count * kChannels,
                out + (at - from) * kChannels);
    at += count;
  }
  position_ = last;
}

}  // namespace editor
