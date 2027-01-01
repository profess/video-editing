#include "engine/sound/sound_chain.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace editor {
namespace {

/// With six digits and always a point, whatever the system's language: a comma would end the
/// filter.
std::string number(double value) {
  constexpr long long kMillion = 1'000'000;
  const long long millionths = std::llround(value * kMillion);
  const long long size = std::llabs(millionths);
  const std::string fraction = std::to_string(size % kMillion);
  return (millionths < 0 ? "-" : "") + std::to_string(size / kMillion) + "." +
         std::string(6 - fraction.size(), '0') + fraction;
}

double from_decibels(double decibels) { return std::pow(10, decibels / 20); }

constexpr std::int64_t kSamplesPerMs = 48;

/// The table of plan 25 §4.1.
std::string filters_of(const SoundEffect& effect) {
  const std::string type = effect.type.name();
  const SoundEffectValues values = values_of(effect);
  const double a = values.amount;
  const double f = values.frequency;
  const double t = values.time;
  if (type == "reduce_noise") return "afftdn=nr=" + number(1 + 0.29 * a) + ":nf=-50:tn=1";
  if (type == "remove_hum") {
    std::string all;
    for (int k = 1; k <= 4; ++k) {
      all +=
          (k == 1 ? "" : ",") + ("equalizer=f=" + number(f * k)) + ":t=q:w=8:g=" + number(-0.4 * a);
    }
    return all;
  }
  if (type == "high_pass") return "highpass=f=" + number(f);
  if (type == "low_pass") return "lowpass=f=" + number(f);
  if (type == "bass") return "bass=g=" + number(0.15 * a) + ":f=120";
  if (type == "presence") return "equalizer=f=3000:t=q:w=1:g=" + number(0.12 * a);
  if (type == "treble") return "treble=g=" + number(0.15 * a) + ":f=6000";
  if (type == "deess") return "deesser=i=" + number(a / 100);
  if (type == "compress") {
    return "acompressor=threshold=" + number(from_decibels(-(6 + 0.24 * a))) +
           ":ratio=" + number(1 + 0.05 * a) +
           ":attack=10:release=200:makeup=" + number(from_decibels(0.08 * a));
  }
  if (type == "gate") {
    return "agate=threshold=" + number(from_decibels(-70 + 0.4 * a)) + ":ratio=4:range=0.06";
  }
  if (type == "echo") {
    return "aecho=1:1:" + number(t) + "|" + number(2 * t) + ":" + number(0.006 * a) + "|" +
           number(0.003 * a);
  }
  if (type == "room") {
    return "aecho=1:1:23|41|67|97:" + number(0.0035 * a) + "|" + number(0.0028 * a) + "|" +
           number(0.002 * a) + "|" + number(0.0014 * a);
  }
  if (type == "telephone") return "highpass=f=300,lowpass=f=3400";
  if (type == "pitch") {
    const double ratio = std::pow(2, values.semitones / 12.0);
    return "asetrate=" + number(std::round(48000 * ratio)) +
           ",aresample=48000,atempo=" + number(1 / ratio);
  }
  return "";  // a test checks that every type has one
}

/// One `atempo` can't be slower than half.
std::string tempo(int speed_percent) {
  const double rate = speed_percent / 100.0;
  return rate < 0.5 ? "atempo=0.5,atempo=" + number(rate / 0.5) : "atempo=" + number(rate);
}

}  // namespace

SoundChain chain_of(const std::vector<SoundEffect>& effects, int speed_percent) {
  SoundChain chain;
  const auto add = [&](const std::string& filters) {
    chain.filters += (chain.filters.empty() ? "" : ",") + filters;
  };
  if (speed_percent != 100) add(tempo(speed_percent));
  for (const SoundEffect& effect : effects) {
    if (does_nothing(effect)) continue;
    add(filters_of(effect));
    const std::string type = effect.type.name();
    if (type == "reduce_noise") chain.delay += 1200;
    if (type == "echo") chain.run_in += 2 * values_of(effect).time * kSamplesPerMs;
    if (type == "room") chain.run_in += 97 * kSamplesPerMs;
  }
  return chain;
}

bool repeats_sound(const std::vector<SoundEffect>& effects) {
  return std::ranges::any_of(effects, [](const SoundEffect& effect) {
    return !does_nothing(effect) && (effect.type.name() == "echo" || effect.type.name() == "room");
  });
}

}  // namespace editor
