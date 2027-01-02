// The sound of clips whose speed changes, measured on made-up sources (plan 27 §4.7a).
#include "engine/sound/line_stretch.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <utility>
#include <vector>

namespace {

using editor::LineStretch;
using editor::SoundLine;
using editor::SoundSource;

constexpr int kPerMs = 48;
using Points = std::vector<std::pair<int, int>>;

/// Lines between points, in ms: from the start, and in the source.
std::vector<SoundLine> lines(const Points& points) {
  std::vector<SoundLine> result;
  for (std::size_t i = 1; i < points.size(); ++i) {
    const auto [at, source] = points[i - 1];
    const auto [end, source_end] = points[i];
    const double speed = std::abs(static_cast<double>(source_end - source) / (end - at));
    result.push_back({at, end, source, source_end, speed >= 0.25 && speed <= 4});
  }
  return result;
}

/// Plays `source` of `length` ms at a speed, forwards or backwards.
std::vector<SoundLine> at_speed(int length, int percent, bool backwards) {
  const int end = static_cast<int>(std::lround(length * 100.0 / percent));
  return lines(backwards ? Points{{0, length}, {end, 0}} : Points{{0, 0}, {end, length}});
}

/// A function of the source sample, on both channels.
template <class Wave>
SoundSource source_of(Wave wave) {
  return [wave](std::int64_t from, float* out, std::int64_t frames) {
    for (std::int64_t i = 0; i < frames; ++i) {
      out[i * 2] = out[i * 2 + 1] = static_cast<float>(wave(from + i));
    }
  };
}

double angle(std::int64_t sample) {
  return 2 * std::numbers::pi * 440 * static_cast<double>(sample) / 48'000;
}
double tone(std::int64_t sample) { return 0.5 * std::sin(angle(sample) + 1.1); }

/// One channel of `ms` milliseconds from the start.
std::vector<double> play(const std::vector<SoundLine>& lines, const SoundSource& source, int ms,
                         std::int64_t block = 2400) {
  LineStretch stretch(lines, source);
  std::vector<double> result;
  std::vector<float> samples(static_cast<std::size_t>(block) * 2);
  for (std::int64_t at = 0; at < std::int64_t{ms} * kPerMs; at += block) {
    stretch.read(at, samples.data(), block);
    for (std::int64_t i = 0; i < block; ++i) {
      EXPECT_EQ(samples[i * 2], samples[i * 2 + 1]);
      result.push_back(samples[i * 2]);
    }
  }
  result.resize(static_cast<std::size_t>(ms) * kPerMs);
  return result;
}

int length_of(const std::vector<SoundLine>& lines) { return static_cast<int>(lines.back().end_ms); }

/// The middle of its energy, in ms.
double middle(const std::vector<double>& samples) {
  double sum = 0;
  double weighted = 0;
  for (std::size_t i = 0; i < samples.size(); ++i) {
    sum += samples[i] * samples[i];
    weighted += samples[i] * samples[i] * static_cast<double>(i);
  }
  return weighted / sum / kPerMs;
}

double loudest(const std::vector<double>& samples, double from_ms, double to_ms) {
  double result = 0;
  for (auto i = static_cast<std::size_t>(from_ms * kPerMs); i < to_ms * kPerMs; ++i) {
    result = std::max(result, std::abs(samples.at(i)));
  }
  return result;
}

TEST(LineStretch, GivesTheInputAtFullSpeed) {
  const auto heard = play(at_speed(1000, 100, false), source_of(tone), 1000);
  for (std::size_t i = 0; i < heard.size(); ++i) ASSERT_NEAR(heard[i], tone(i), 1e-5) << i;
}

TEST(LineStretch, LastsExactlyAsLongAsTheClip) {
  const auto one = source_of([](std::int64_t) { return 0.5; });
  for (const bool backwards : {false, true}) {
    for (const int speed : {30, 77, 100, 150, 399}) {
      const auto clip = at_speed(1000, speed, backwards);
      const int length = length_of(clip);
      const auto heard = play(clip, one, length + 50);
      const auto last = std::find_if(heard.rbegin(), heard.rend(), [](double s) { return s != 0; });
      EXPECT_EQ(heard.rend() - last, length * kPerMs) << speed;
      EXPECT_NEAR(heard.front(), 0.5, 1e-5);
      EXPECT_NEAR(heard[static_cast<std::size_t>(length) * kPerMs - 1], 0.5, 1e-5);
    }
  }
}

TEST(LineStretch, KeepsShortSoundsInTheirPlaces) {
  // 50 ms of a tone in silence: never off by more than a frame at 60 fps.
  for (const int burst : {200, 487, 731}) {
    const auto source = source_of([&](std::int64_t sample) {
      return std::abs(sample - burst * kPerMs) < 25 * kPerMs ? tone(sample) : 0.0;
    });
    for (const bool backwards : {false, true}) {
      for (const int speed : {40, 60, 80, 100, 130, 200, 300}) {
        const auto clip = at_speed(1000, speed, backwards);
        const double expected = (backwards ? 1000 - burst : burst) * 100.0 / speed;
        EXPECT_NEAR(middle(play(clip, source, length_of(clip))), expected, 16.7)
            << burst << " at " << speed << (backwards ? " backwards" : "");
      }
    }
  }
}

TEST(LineStretch, KeepsPitchAndLevel) {
  for (const bool backwards : {false, true}) {
    for (const int speed : {25, 50, 75, 100, 150, 300, 400}) {
      const auto clip = at_speed(2000, speed, backwards);
      const auto heard = play(clip, source_of(tone), length_of(clip));
      double square = 0;
      int rises = 0;
      std::size_t first = 0;
      std::size_t last = 0;
      for (std::size_t i = 1; i < heard.size(); ++i) {
        square += heard[i] * heard[i];
        if (heard[i - 1] < 0 && heard[i] >= 0) {
          if (rises++ == 0) first = i;
          last = i;
        }
      }
      const double level = std::sqrt(square / static_cast<double>(heard.size()));
      EXPECT_NEAR(level, 0.5 / std::numbers::sqrt2, 0.02 * 0.354) << speed;
      EXPECT_NEAR((rises - 1) * 48'000.0 / static_cast<double>(last - first), 440, 3) << speed;
    }
  }
}

TEST(LineStretch, IsSilentWhereThePictureStandsStill) {
  const auto heard =
      play(lines({{0, 0}, {400, 400}, {900, 400}, {1500, 1000}}), source_of(tone), 1500);
  EXPECT_EQ(loudest(heard, 420, 880), 0);
  // It fades out before, and in again before the end.
  EXPECT_GT(loudest(heard, 380, 385), 0.3);
  EXPECT_LT(loudest(heard, 395, 400), 0.1);
  EXPECT_LT(loudest(heard, 880, 885), 0.1);
  EXPECT_GT(loudest(heard, 900, 920), 0.4);
}

TEST(LineStretch, IsSilentWhereItIsTooFast) {
  // 100 to 600 % in steps of 50 %, 100 ms each.
  Points points{{0, 0}};
  for (int speed = 100; speed <= 600; speed += 50) {
    points.emplace_back(points.back().first + 100, points.back().second + speed);
  }
  const auto heard = play(lines(points), source_of(tone), points.back().first);
  EXPECT_GT(loudest(heard, 0, 50), 0.4);
  EXPECT_GT(loudest(heard, 600, 680), 0.4);  // 400 %
  EXPECT_EQ(loudest(heard, 720, 1100), 0);   // above
}

class LineStretchOfLength : public testing::TestWithParam<int> {};

TEST_P(LineStretchOfLength, NeverClicks) {
  const int length = GetParam();
  // No edge of the range is where the tone is 0, so that breaking off is a step.
  double usual = 0;
  for (std::int64_t i = 0; i < 48'000; ++i)
    usual = std::max(usual, std::abs(tone(i + 1) - tone(i)));
  for (const int speed : {25, 50, 75, 100, 150, 300}) {
    const int end = static_cast<int>(std::lround(length * 100.0 / speed));
    auto loop = at_speed(length, speed, false);
    // The round after the jump begins 1 ms early, see `SoundLine`.
    loop.push_back({end, 2 * end + 1, 0, length, true});
    const std::vector<std::pair<const char*, std::vector<SoundLine>>> clips = {
        {"forwards", at_speed(length, speed, false)},
        {"backwards", at_speed(length, speed, true)},
        {"loop", loop},
        {"and back", lines({{0, 0}, {end, length}, {2 * end, 0}})}};
    for (const auto& [name, clip] : clips) {
      // Silence outside, as where a file ends.
      const auto source = source_of([&](std::int64_t sample) {
        return sample >= 0 && sample < length * kPerMs ? tone(sample) : 0.0;
      });
      const auto heard = play(clip, source, length_of(clip));
      double largest = 0;
      for (std::size_t i = 1; i < heard.size(); ++i) {
        largest = std::max(largest, std::abs(heard[i] - heard[i - 1]));
      }
      EXPECT_LT(largest, 1.5 * usual) << name << ", " << length << " ms at " << speed << " %";
    }
  }
}

INSTANTIATE_TEST_SUITE_P(Sources, LineStretchOfLength, testing::Values(1000, 1005, 1007, 1010));

TEST(LineStretch, NeverReadsWhatWasCutAway) {
  // The clip uses 300 to 700 ms.
  for (const bool backwards : {false, true}) {
    for (const int end : {100, 400, 1600}) {
      const auto source = [](std::int64_t from, float* out, std::int64_t frames) {
        EXPECT_GE(from, 300 * kPerMs);
        EXPECT_LE(from + frames, 700 * kPerMs);
        std::fill(out, out + frames * 2, 0.0F);
      };
      play(lines(backwards ? Points{{0, 700}, {end, 300}} : Points{{0, 300}, {end, 700}}), source,
           end + 100);
    }
  }
}

TEST(LineStretch, DoesNotDependOnTheSizeOfTheBlocks) {
  const auto clip = lines({{0, 0}, {300, 150}, {700, 950}, {900, 950}, {1500, 300}});
  EXPECT_EQ(play(clip, source_of(tone), 1500, 2400), play(clip, source_of(tone), 1500, 512));
}

TEST(LineStretch, StartsAnywhere) {
  // At full speed every start gives the same.
  LineStretch stretch(at_speed(1000, 100, false), source_of(tone));
  std::vector<float> samples(200);
  for (const std::int64_t from : {20'000, 47'950, 3, 959, 960}) {
    stretch.read(from, samples.data(), 100);
    for (std::int64_t i = 0; i < 100; ++i) {
      EXPECT_NEAR(samples[i * 2], from + i < 48'000 ? tone(from + i) : 0, 1e-5) << from + i;
    }
  }
}

}  // namespace
