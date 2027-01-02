// Plan 25: sound effects, clips with a speed, pan, ducking, the limiter, and working out loudness.
// The expected values were worked out from the tables in the plan, or measured with another tool.
#include <gtest/gtest.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <clocale>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <numbers>
#include <set>
#include <string>
#include <vector>

#include "analysis/loudness.hpp"
#include "document/sound_effects.hpp"
#include "engine/sound/mixer.hpp"
#include "engine/sound/sound_filter.hpp"
#include "footage/mix_loudness.hpp"
#include "support.hpp"

namespace {

namespace fs = std::filesystem;
using editor::AudioPlan;
using editor::AudioPlanEntry;
using editor::SoundChain;
using editor::SoundEffect;
using editor::SoundFilter;
using editor::SoundSource;
using nlohmann::json;
using Samples = std::vector<float>;  // stereo

constexpr std::int64_t kRate = 48'000;

// --- making and measuring sound ---

/// The same on both sides.
SoundSource signal(std::function<double(std::int64_t)> at) {
  return [at = std::move(at)](std::int64_t from, float* out, std::int64_t frames) {
    for (std::int64_t i = 0; i < frames; ++i) {
      out[i * 2] = out[i * 2 + 1] = static_cast<float>(at(from + i));
    }
  };
}

double sine(double hz, std::int64_t at) {
  return std::sin(2 * std::numbers::pi * hz * static_cast<double>(at) / kRate);
}

SoundSource tone(double hz, double size = 0.1) {
  return signal([=](std::int64_t at) { return size * sine(hz, at); });
}

/// 50 ms of 1 kHz with soft edges of 5 ms, from `start` on.
double burst_at(std::int64_t start, std::int64_t at) {
  constexpr std::int64_t kLength = kRate / 20;
  constexpr std::int64_t kEdge = kRate / 200;
  const std::int64_t i = at - start;
  if (i < 0 || i >= kLength) return 0;
  const double edge =
      std::min({1.0, static_cast<double>(i) / kEdge, static_cast<double>(kLength - i) / kEdge});
  return 0.3 * edge * sine(1000, i);
}
SoundSource burst(std::int64_t start) {
  return signal([=](std::int64_t at) { return burst_at(start, at); });
}

Samples read(SoundFilter& filter, std::int64_t from, std::int64_t frames) {
  Samples samples(static_cast<std::size_t>(frames * 2));
  filter.read(from, samples.data(), frames);
  return samples;
}

/// The left side from `from` to `to`, in samples.
double rms(const Samples& samples, std::int64_t from, std::int64_t to) {
  double power = 0;
  for (std::int64_t i = from; i < to; ++i) {
    const double sample = samples[static_cast<std::size_t>(i * 2)];
    power += sample * sample;
  }
  return std::sqrt(power / static_cast<double>(to - from));
}
double decibels(double ratio) { return 20 * std::log10(ratio); }

double largest(const Samples& samples) {
  double most = 0;
  for (const float sample : samples) most = std::max<double>(most, std::abs(sample));
  return most;
}
double difference(const Samples& a, const Samples& b, std::size_t offset = 0) {
  double most = 0;
  for (std::size_t i = 0; i < a.size(); ++i) {
    most = std::max<double>(most, std::abs(a[i] - b[offset + i]));
  }
  return most;
}

/// The centre of the energy, in samples.
double middle(const Samples& samples) {
  double power = 0;
  double moment = 0;
  for (std::size_t i = 0; i < samples.size() / 2; ++i) {
    const double p = static_cast<double>(samples[i * 2]) * samples[i * 2];
    power += p;
    moment += p * static_cast<double>(i);
  }
  return moment / power;
}

SoundEffect effect(const std::string& type, const json& settings = json::object()) {
  json all = settings;
  all["type"] = type;
  return rfl::json::read<SoundEffect>(all.dump()).value();
}

Samples through(const std::vector<SoundEffect>& effects, const SoundSource& source,
                std::int64_t from, std::int64_t frames, int speed = 100) {
  SoundFilter filter(editor::chain_of(effects, speed), speed / 100.0, source);
  return read(filter, from, frames);
}

/// How much louder a tone gets, in decibels.
double gain(const SoundEffect& effect, double hz) {
  const Samples before = through({}, tone(hz), kRate, kRate);
  return decibels(rms(through({effect}, tone(hz), kRate, kRate), 0, kRate) / rms(before, 0, kRate));
}

// --- the chains ---

TEST(SoundChain, EveryTypeHasOneThatWorksAtEveryValue) {
  for (const editor::SoundEffectKind& kind : editor::sound_effect_kinds()) {
    std::vector<json> all = {json::object()};
    for (const editor::SoundEffectSetting& setting : editor::sound_effect_settings()) {
      const auto& range = kind.*setting.range;
      if (!range) continue;
      EXPECT_LE(range->least, range->preset);
      EXPECT_LE(range->preset, range->most);
      const bool amount = setting.name == "amount_percent";
      all.push_back({{setting.name, amount && range->least == 0 ? 1 : range->least}});
      all.push_back({{setting.name, range->most}});
    }
    for (const json& settings : all) {
      SCOPED_TRACE(kind.type + " " + settings.dump());
      const SoundChain chain = editor::chain_of({effect(kind.type, settings)}, 100);
      ASSERT_FALSE(chain.filters.empty());
      EXPECT_NO_THROW(SoundFilter(chain, 1, tone(440)));
    }
  }
}

TEST(SoundChain, LeavesOutWhatDoesNothing) {
  EXPECT_EQ(
      editor::chain_of({effect("bass", {{"amount_percent", 0}}),
                        effect("pitch", {{"semitones", 0}}), effect("room", {{"enabled", false}})},
                       100)
          .filters,
      "");
}

TEST(SoundChain, WritesAndReadsNumbersWithAPointInEveryLanguage) {
  const std::string before = std::setlocale(LC_ALL, nullptr);
  if (!std::setlocale(LC_ALL, "de_DE.UTF-8") && !std::setlocale(LC_ALL, "de_DE")) {
    GTEST_SKIP() << "this Mac has no German";
  }
  const auto chain = editor::chain_of({effect("bass", {{"amount_percent", 30}})}, 125);
  // 0.12 * -4 = -0.48, so a whole part of 0 with a sign.
  const auto negative = editor::chain_of({effect("presence", {{"amount_percent", -4}})}, 100);
  Samples heard;
  EXPECT_NO_THROW({
    SoundFilter filter(chain, 1.25, tone(440));
    heard = read(filter, 0, kRate);
  });
  std::setlocale(LC_ALL, before.c_str());
  EXPECT_EQ(chain.filters, "atempo=1.250000,bass=g=4.500000:f=120");
  EXPECT_EQ(negative.filters, "equalizer=f=3000:t=q:w=1:g=-0.480000");
  EXPECT_GT(largest(heard), 0.05);
}

TEST(SoundEffects, ChangeTheTonesTheyShould) {
  const SoundEffect bass = effect("bass", {{"amount_percent", 100}});
  EXPECT_NEAR(gain(bass, 40), 14.7, 0.5);
  EXPECT_NEAR(gain(bass, 1000), 0, 0.2);
  EXPECT_NEAR(gain(effect("telephone"), 100), -19, 1);
  EXPECT_NEAR(gain(effect("telephone"), 1000), 0, 0.3);
  EXPECT_NEAR(gain(effect("remove_hum"), 50), -33, 2);
  EXPECT_NEAR(gain(effect("remove_hum"), 440), -1.4, 0.5);
}

TEST(SoundEffects, AreNotLate) {
  const std::int64_t start = 2 * kRate;
  const double before = middle(through({}, burst(start), start - kRate / 2, kRate));
  for (const editor::SoundEffectKind& kind : editor::sound_effect_kinds()) {
    // Their middle moves without a delay: `pitch` shifts sounds a little, two repeat them, and
    // `compress` makes the end of a burst quieter than its beginning.
    if (std::set<std::string>{"pitch", "echo", "room", "compress"}.contains(kind.type)) continue;
    const Samples after = through({effect(kind.type)}, burst(start), start - kRate / 2, kRate);
    EXPECT_GT(largest(after), 0.05) << kind.type;
    EXPECT_NEAR(middle(after), before, 48) << kind.type;
  }
}

TEST(SoundEffects, MoveThePitchAndKeepTheLength) {
  const Samples high =
      through({effect("pitch", {{"semitones", 12}})}, tone(440), 2 * kRate, 2 * kRate);
  int crossings = 0;
  for (std::size_t i = 1; i < high.size() / 2; ++i) {
    crossings += high[(i - 1) * 2] < 0 && high[i * 2] >= 0;
  }
  EXPECT_NEAR(crossings / 2.0, 880, 5);
}

// --- reading through a filter ---

TEST(SoundFilter, GivesTheSameInPieces) {
  const std::vector<SoundEffect> effects = {effect("compress"), effect("echo")};
  const Samples whole = through(effects, tone(300, 0.4), 5'000, 20'000);
  SoundFilter filter(editor::chain_of(effects, 100), 1, tone(300, 0.4));
  Samples pieces;
  for (std::int64_t at = 5'000; at < 25'000; at += 1'000) {
    std::ranges::copy(read(filter, at, 1'000), std::back_inserter(pieces));
  }
  EXPECT_EQ(difference(pieces, whole), 0);
}

TEST(SoundFilter, GivesTheSameAfterAJump) {
  const SoundEffect echo = effect("echo", {{"time_ms", 1000}});
  std::vector<std::vector<SoundEffect>> all = {{echo}, {echo, echo}, {echo, effect("room")}};
  for (const editor::SoundEffectKind& kind : editor::sound_effect_kinds()) {
    if (kind.type != "pitch" && kind.type != "reduce_noise") all.push_back({effect(kind.type)});
  }
  for (const auto& effects : all) {
    SCOPED_TRACE(effects.front().type.name());
    const Samples played = through(effects, tone(300), 0, 6 * kRate);
    SoundFilter filter(editor::chain_of(effects, 100), 1, tone(300));
    read(filter, 100, 100);
    EXPECT_LT(difference(read(filter, 5 * kRate, kRate), played, 5 * kRate * 2), 0.001);
  }
}

TEST(SoundFilter, FindsABurstAtItsPlaceAfterAJumpAtAnySpeed) {
  struct Case {
    std::vector<SoundEffect> effects;
    int speed;
  };
  for (const Case& c : std::vector<Case>{{{effect("pitch", {{"semitones", 4}})}, 100},
                                         {{}, 200},
                                         {{}, 50},
                                         {{}, 125},
                                         {{}, 400}}) {
    SCOPED_TRACE(c.speed);
    const std::int64_t at = 5 * kRate + kRate / 2;
    const SoundSource source = burst(at * c.speed / 100);
    const Samples played = through(c.effects, source, 0, 6 * kRate, c.speed);
    const Samples jumped = through(c.effects, source, 5 * kRate, kRate, c.speed);
    EXPECT_GT(largest(jumped), 0.1);
    EXPECT_NEAR(middle(jumped) + 5 * kRate, middle(played), 0.030 * kRate);
  }
}

TEST(SoundFilter, PlaysABurstWhereTheSpeedPutsIt) {
  // The burst begins at 2.0 s of the file and is 50 ms long; it is where its middle belongs.
  for (const auto& [speed, begins] : std::vector<std::pair<int, double>>{{200, 1.0}, {50, 4.0}}) {
    const Samples heard = through({}, burst(2 * kRate), 0, 5 * kRate, speed);
    EXPECT_GT(largest(heard), 0.1);
    EXPECT_NEAR(middle(heard) / kRate, begins + 0.025 * 100 / speed, 0.030) << speed;
  }
}

// --- the mixer ---

/// A file of 16-bit samples, deleted at the end.
class SoundFile {
 public:
  SoundFile(const std::string& name, double seconds,
            const std::function<std::pair<double, double>(std::int64_t)>& at)
      : path_(fs::temp_directory_path() /
              ("sound_test_" + std::to_string(getpid()) + "_" + name + ".wav")) {
    const auto frames = static_cast<std::uint32_t>(seconds * kRate);
    std::ofstream out(path_, std::ios::binary);
    const auto number = [&](std::uint32_t value, int bytes) {
      for (int i = 0; i < bytes; ++i) out.put(static_cast<char>(value >> (8 * i) & 0xFF));
    };
    out << "RIFF";
    number(36 + frames * 4, 4);
    out << "WAVEfmt ";
    number(16, 4);
    number(1, 2);
    number(2, 2);
    number(kRate, 4);
    number(kRate * 4, 4);
    number(4, 2);
    number(16, 2);
    out << "data";
    number(frames * 4, 4);
    for (std::uint32_t i = 0; i < frames; ++i) {
      const auto [left, right] = at(i);
      number(static_cast<std::uint32_t>(std::lround(left * 32767)), 2);
      number(static_cast<std::uint32_t>(std::lround(right * 32767)), 2);
    }
  }
  ~SoundFile() { fs::remove(path_); }
  SoundFile(const SoundFile&) = delete;
  SoundFile& operator=(const SoundFile&) = delete;
  const fs::path& path() const { return path_; }

 private:
  fs::path path_;
};

/// The same on both sides.
auto both(std::function<double(std::int64_t)> at) {
  return [at = std::move(at)](std::int64_t i) { return std::pair(at(i), at(i)); };
}

Samples mix(const AudioPlan& plan, const std::map<std::string, fs::path>& files, std::int64_t from,
            std::int64_t frames) {
  editor::Mixer mixer(plan, files);
  Samples samples(static_cast<std::size_t>(frames * 2));
  constexpr std::int64_t kBlock = 2'400;
  for (std::int64_t at = 0; at < frames; at += kBlock) {
    mixer.render(from + at, &samples[static_cast<std::size_t>(at * 2)],
                 std::min(kBlock, frames - at));
  }
  return samples;
}

/// Not json itself: `{x}` would be a copy of x and no list with x in it.
using Jsons = std::vector<json>;

/// A project whose clips all show `file`, which has sound for a minute.
AudioPlan plan_of(const Jsons& tracks, const json& more = json::object()) {
  json document = {{"settings", {{"fps", 50}}}, {"tracks", tracks}};
  if (!more.is_null()) document.update(more);
  int number = 0;
  for (json& track : document["tracks"]) {
    track["id"] = "t" + std::to_string(number++);
    track["name"] = "Track";
  }
  const editor::SourceFacts facts = {
      .rate = {50, 1}, .frame_count = 3000, .width = 16, .height = 9, .has_audio = true};
  return editor::audio_plan(parse(document), {{"a", facts}, {"b", facts}});
}
json clip(const std::string& id, const std::string& asset, int at, int in, int out,
          const json& more = json::object()) {
  json result = {{"id", id},
                 {"asset_id", asset},
                 {"timeline_start_ms", at},
                 {"source_in_ms", in},
                 {"source_out_ms", out}};
  if (!more.is_null()) result.update(more);
  return result;
}
json audio(const Jsons& clips, const json& more = json::object()) {
  json track = {{"kind", "audio"}, {"clips", clips}};
  if (!more.is_null()) track.update(more);
  return track;
}
json sound_effects(const Jsons& list) { return {{"sound_effects", list}}; }

TEST(Mixer, KeepsTheSumBelowTheLimitWithoutFlatTops) {
  const SoundFile file("loud", 2, both([](std::int64_t i) { return 0.8 * sine(440, i); }));
  const Samples heard =
      mix(plan_of({audio({clip("x", "a", 0, 0, 2000)}), audio({clip("y", "a", 0, 0, 2000)})}),
          {{"a", file.path()}}, 0, kRate);
  EXPECT_LE(largest(heard), 1);
  EXPECT_GT(largest(heard), 0.9);
  const double top = largest(heard);
  int equal = 1;
  int most = 1;
  for (std::size_t i = 1; i < heard.size() / 2; ++i) {
    const bool flat = std::abs(heard[i * 2]) > top * 0.99 && heard[i * 2] == heard[i * 2 - 2];
    equal = flat ? equal + 1 : 1;
    most = std::max(most, equal);
  }
  EXPECT_LE(most, 2);
}

TEST(Mixer, DoesNotTouchWhatIsNotTooLoud) {
  const auto at = [](std::int64_t i) { return 0.9 * sine(440, i); };
  const SoundFile file("below", 1, both(at));
  const Samples heard =
      mix(plan_of({audio({clip("x", "a", 0, 0, 1000)})}), {{"a", file.path()}}, 0, kRate);
  for (std::int64_t i = 0; i < kRate; ++i) {
    ASSERT_NEAR(heard[static_cast<std::size_t>(i * 2)], at(i), 1e-4) << i;
  }
}

TEST(Mixer, PansAndChoosesChannels) {
  const SoundFile file("sides", 1, [](std::int64_t) { return std::pair(0.4, 0.1); });
  const auto heard = [&](const json& properties, const json& track = json::object(),
                         const json& project = json::object()) {
    const Samples samples =
        mix(plan_of({audio({clip("x", "a", 0, 0, 1000, properties)}, track)}, project),
            {{"a", file.path()}}, kRate / 2, 10);
    return std::pair(std::round(samples[0] * 1000) / 1000, std::round(samples[1] * 1000) / 1000);
  };
  using Sides = std::pair<float, float>;
  EXPECT_EQ(heard({}), Sides(0.4F, 0.1F));
  EXPECT_EQ(heard({{"pan_percent", 50}}), Sides(0.2F, 0.1F));
  EXPECT_EQ(heard({{"pan_percent", -100}}), Sides(0.4F, 0.0F));
  EXPECT_EQ(heard({{"channels", "left"}}), Sides(0.4F, 0.4F));
  EXPECT_EQ(heard({{"channels", "right"}}), Sides(0.1F, 0.1F));
  EXPECT_EQ(heard({{"channels", "mono"}}), Sides(0.25F, 0.25F));
  EXPECT_EQ(heard({{"channels", "swapped"}}), Sides(0.1F, 0.4F));
  EXPECT_EQ(heard({{"channels", "left"}, {"pan_percent", 50}}), Sides(0.2F, 0.4F));
  EXPECT_EQ(heard({}, {{"volume_percent", 50}}), Sides(0.2F, 0.05F));
  EXPECT_EQ(heard({}, {{"pan_percent", 50}}), Sides(0.2F, 0.1F));
  EXPECT_EQ(heard({}, {}, {{"sound", {{"volume_percent", 200}}}}), Sides(0.8F, 0.2F));
}

TEST(Mixer, PlaysAMadeSoundThroughTheSpeed) {
  // The made file begins at 1 s of the source, so its burst at 1 s is at 2 s of the source.
  const SoundFile original("original", 4, both([](std::int64_t) { return 0.0; }));
  const SoundFile made("made", 3, both([](std::int64_t i) { return burst_at(kRate, i); }));
  const json fast = {{"retime", {{"speed_percent", 200}, {"duration_ms", 1000}}}};
  editor::Mixer mixer(plan_of({audio({clip("x", "a", 0, 1500, 3500, fast)})}),
                      {{"a", original.path()}},
                      {{"x", {.picture = {}, .sound = editor::MadeFile{made.path(), 1000}}}});
  Samples heard(static_cast<std::size_t>(kRate * 2));
  for (std::int64_t at = 0; at < kRate; at += 2'400) mixer.render(at, &heard[at * 2], 2'400);
  EXPECT_GT(largest(heard), 0.2);
  EXPECT_NEAR(middle(heard) / kRate, 0.25 + 0.0125, 0.030);
}

/// 2 s of the file, from 1 s on, backwards.
json backwards(const json& more = json::object()) {
  json result = {
      {"retime",
       {{"speed_percent", 100},
        {"duration_ms", 2000},
        {"points",
         {{{"at_ms", 0}, {"source_ms", 3000}}, {{"at_ms", 2000}, {"source_ms", 1000}}}}}}};
  if (!more.is_null()) result.update(more);
  return result;
}

TEST(Mixer, PlaysAMadeSoundBackwards) {
  // Its burst at 0.5 s is at 1.5 s of the source, so 1.5 s after the clip's start.
  const SoundFile original("original", 4, both([](std::int64_t) { return 0.0; }));
  const SoundFile made("made", 3, both([](std::int64_t i) { return burst_at(kRate / 2, i); }));
  json track = audio({clip("x", "a", 0, 1000, 3000, backwards())});
  track["kind"] = "video";
  editor::Mixer mixer(plan_of({track}), {{"a", original.path()}},
                      {{"x", {.picture = {}, .sound = editor::MadeFile{made.path(), 1000}}}});
  Samples heard(static_cast<std::size_t>(kRate * 4));
  for (std::int64_t at = 0; at < 2 * kRate; at += 2'400) mixer.render(at, &heard[at * 2], 2'400);
  EXPECT_GT(largest(heard), 0.2);
  EXPECT_NEAR(middle(heard) / kRate, 1.5 - 0.025, 0.030);
}

TEST(Mixer, ChangesTheSoundOfAClipThatRunsBackwards) {
  const SoundFile file("burst", 4, both([](std::int64_t i) { return burst_at(2 * kRate, i); }));
  const auto heard = [&](const json& more) {
    json track = audio({clip("x", "a", 0, 1000, 3000, backwards(more))});
    track["kind"] = "video";
    return mix(plan_of({track}), {{"a", file.path()}}, 0, 2 * kRate);
  };
  const Samples plain = heard(json::object());
  EXPECT_NEAR(middle(plain) / kRate, 1 - 0.025, 0.030);
  // Without a speed in the chain: the burst stays where it is, and has an echo.
  const Samples echo = heard(sound_effects({{{"type", "echo"}, {"time_ms", 400}}}));
  const auto after = [](const Samples& samples) {
    return largest(Samples(samples.begin() + 2 * (kRate * 13 / 10), samples.end()));
  };
  EXPECT_LT(after(plain), 0.001);
  EXPECT_GT(after(echo), 0.01);
  const Samples left = heard({{"pan_percent", -100}});
  double right = 0;
  for (std::size_t i = 1; i < left.size(); i += 2)
    right = std::max<double>(right, std::abs(left[i]));
  EXPECT_LT(right, 0.001);
  EXPECT_GT(largest(left), 0.2);
}

TEST(Mixer, PlaysAClipAtItsSpeedWithItsVolume) {
  const SoundFile file("burst", 4, both([](std::int64_t i) { return burst_at(2 * kRate, i); }));
  const json fast = {{"retime", {{"speed_percent", 200}, {"duration_ms", 2000}}},
                     {"volume_percent", 50}};
  json track = audio({clip("x", "a", 0, 0, 4000, fast)});
  track["kind"] = "video";
  const Samples heard = mix(plan_of({track}), {{"a", file.path()}}, 0, 2 * kRate);
  EXPECT_NEAR(middle(heard) / kRate, 1.0125, 0.030);
  EXPECT_NEAR(largest(heard), 0.15, 0.03);
}

/// How loud the echo is that a clip of `a` begins with. The burst is the last 200 ms to 150 ms
/// before 2 s in the file.
double echo_heard(const Jsons& clips, std::int64_t from) {
  const SoundFile file("echo", 6,
                       both([](std::int64_t i) { return burst_at(2 * kRate - kRate / 5, i); }));
  return largest(mix(plan_of({audio(clips)}), {{"a", file.path()}}, from, kRate));
}

TEST(Mixer, EchoesOnlyWhatIsHeard) {
  const json echo = sound_effects({{{"type", "echo"}, {"time_ms", 400}}});
  // The clip begins just after the burst.
  EXPECT_LT(echo_heard({clip("x", "a", 0, 2000, 5000, echo)}, 0), 0.001);
  // It was only split there, so the sound goes on.
  EXPECT_GT(
      echo_heard({clip("w", "a", 0, 0, 2000), clip("x", "a", 2000, 2000, 5000, echo)}, 2 * kRate),
      0.01);
  for (const json& off :
       {json{{"muted", true}}, json{{"volume_percent", 0}}, json{{"disabled", true}}}) {
    EXPECT_LT(echo_heard({clip("w", "a", 0, 0, 2000, off), clip("x", "a", 2000, 2000, 5000, echo)},
                         2 * kRate),
              0.001)
        << off;
  }
}

TEST(Mixer, EchoesPastAShortPieceOnlyWhatIsHeard) {
  const json echo = sound_effects({{{"type", "echo"}, {"time_ms", 400}}});
  const auto heard = [&](const json& first) {
    return echo_heard({clip("v", "a", 0, 0, 2000, first), clip("w", "a", 2000, 2000, 2200),
                       clip("x", "a", 2200, 2200, 5000, echo)},
                      2 * kRate + kRate / 5);
  };
  EXPECT_LT(heard({{"muted", true}}), 0.001);
  EXPECT_GT(heard(json::object()), 0.01);
}

TEST(Mixer, EchoesTheSoundOfACrossfade) {
  // The crossfade of 1 s begins 500 ms before the in point at 2 s, and the burst is there.
  json echo = sound_effects({{{"type", "echo"}, {"time_ms", 400}}});
  echo["transition_in"] = {{"type", "crossfade"}, {"duration_ms", 1000}};
  const SoundFile other("other", 4, both([](std::int64_t) { return 0.0; }));
  const SoundFile file("crossfade", 6,
                       both([](std::int64_t i) { return burst_at(2 * kRate - kRate / 5, i); }));
  const Samples heard =
      mix(plan_of({audio({clip("w", "b", 0, 0, 2000), clip("x", "a", 2000, 2000, 5000, echo)})}),
          {{"a", file.path()}, {"b", other.path()}}, 0, 3 * kRate);
  // The burst itself, faded in, and its first echo 400 ms later.
  EXPECT_GT(largest({heard.begin() + 2 * 86'400, heard.begin() + 2 * 88'800}), 0.02);
  EXPECT_GT(largest({heard.begin() + 2 * 105'600, heard.begin() + 2 * 108'000}), 0.01);
}

TEST(Mixer, DucksWhileOtherTracksAreHeard) {
  // Music on the left side only, speech on the right side from 1 s to 2 s.
  const SoundFile music("music", 5, [](std::int64_t) { return std::pair(0.4, 0.0); });
  const SoundFile speech("speech", 5, [](std::int64_t i) {
    return std::pair(0.0, i >= kRate && i < 2 * kRate ? 0.2 * sine(440, i) : 0.0);
  });
  const std::map<std::string, fs::path> files = {{"a", music.path()}, {"b", speech.path()}};
  const auto plan = [&](const json& speaking) {
    return plan_of({audio({clip("s", "b", 0, 0, 5000)}, speaking),
                    audio({clip("m", "a", 0, 0, 5000)}, {{"duck_percent", 75}})});
  };
  const Samples heard = mix(plan(json::object()), files, 0, 4 * kRate);
  const auto gain_at = [&](double seconds) {
    return heard[static_cast<std::size_t>(seconds * kRate) * 2] / 0.4;
  };
  EXPECT_NEAR(gain_at(0.99), 1, 0.001);
  EXPECT_NEAR(gain_at(1.05), 1 - 0.05 / 0.15, 0.07);
  for (const double at : {1.13, 1.5, 2.0, 2.49}) EXPECT_NEAR(gain_at(at), 0.25, 0.001) << at;
  EXPECT_NEAR(gain_at(2.7), 0.25 + 0.2 / 0.6, 0.02);
  for (const double at : {2.97, 3.5}) EXPECT_NEAR(gain_at(at), 1, 0.001) << at;
  // Starting in the middle gives the same.
  for (const double at : {1.02, 1.5, 2.3, 2.7, 3.5}) {
    const auto from = static_cast<std::int64_t>(at * kRate);
    EXPECT_LT(difference(mix(plan(json::object()), files, from, 4'800), heard,
                         static_cast<std::size_t>(from) * 2),
              0.001)
        << at;
  }
  // A muted track is no key.
  const Samples alone = mix(plan({{"muted", true}}), files, kRate, kRate);
  EXPECT_NEAR(alone[kRate], 0.4, 0.001);
}

// --- loudness ---

editor::FootageIndex measured(std::vector<int> windows) {
  editor::FootageIndex index{.filename = "file", .layers = {}};
  index.layers.loudness.emplace();
  index.layers.loudness->status = editor::LayerStatus::ready;
  index.layers.loudness->data = editor::LoudnessData{.windows = std::move(windows)};
  return index;
}
editor::FootageIndexes constant(int db10) { return {{"a", measured(std::vector<int>(100, db10))}}; }
editor::ProjectDocument document(const Jsons& tracks, const json& more = json::object()) {
  json result = {{"settings", json::object()}, {"tracks", tracks}};
  if (!more.is_null()) result.update(more);
  int number = 0;
  for (json& track : result["tracks"]) {
    track["id"] = "t" + std::to_string(number++);
    track["name"] = "Track";
  }
  return parse(result);
}

TEST(Loudness, AddsUpWhatIsHeard) {
  const auto one = clip("x", "a", 0, 0, 10'000);
  const auto other = clip("y", "a", 0, 0, 10'000);
  const auto index = constant(-200);
  using editor::mix_loudness;
  EXPECT_EQ(mix_loudness(document({audio({one})}), index), -200);
  EXPECT_EQ(mix_loudness(document({audio({one}), audio({other})}), index), -170);
  EXPECT_EQ(mix_loudness(document({audio({one}, {{"volume_percent", 50}})}), index), -260);
  EXPECT_EQ(mix_loudness(document({audio({one})}, {{"sound", {{"volume_percent", 50}}}}), index),
            -260);
  json half = one;
  half["volume_percent"] = 50;
  EXPECT_EQ(mix_loudness(document({audio({half})}), index), -260);
  EXPECT_EQ(mix_loudness(document({audio({one}, {{"muted", true}})}), index), std::nullopt);
}

TEST(Loudness, KnowsWhereAClipWithPointsIs) {
  // 10 s of -20 LUFS, then of -40. The freeze of the quiet part isn't heard.
  std::vector<int> windows(100, -200);
  windows.resize(200, -400);
  const editor::FootageIndexes index = {{"a", measured(windows)}};
  const auto loudness = [&](const Jsons& points, int out, int length) {
    json track = audio({clip(
        "x", "a", 0, 0, out,
        {{"retime", {{"speed_percent", 100}, {"duration_ms", length}, {"points", points}}}})});
    track["kind"] = "video";
    return editor::mix_loudness(document({track}), index);
  };
  const auto point = [](int at, int source) { return json{{"at_ms", at}, {"source_ms", source}}; };
  EXPECT_EQ(loudness({point(0, 5000), point(5000, 0)}, 5000, 5000), -200);
  EXPECT_EQ(loudness({point(0, 0), point(1000, 1000), point(9000, 1000), point(10'000, 2000)}, 2000,
                     10'000),
            -200);
}

TEST(Loudness, LeavesOutWhatIsMuchQuieter) {
  std::vector<int> windows(50, -200);
  windows.resize(100, -700);
  EXPECT_EQ(editor::loudness_of({.windows = windows}, 0, 10'000), -200);
  EXPECT_EQ(editor::loudness_of({.windows = std::vector<int>(10, -700)}, 0, 1000), std::nullopt);
  // Halfway between: -40 is 20 LU under the rest.
  std::ranges::replace(windows, -700, -400);
  EXPECT_EQ(editor::loudness_of({.windows = windows}, 0, 10'000), -200);
}

TEST(Loudness, CountsOnlyWindowsInsideTheRange) {
  std::vector<int> windows(20, -100);
  for (std::size_t i = 7; i <= 13; ++i) windows[i] = -300;
  EXPECT_EQ(editor::loudness_of({.windows = windows}, 500, 1500), -300);  // windows 7 to 13
  EXPECT_EQ(editor::loudness_of({.windows = windows}, 950, 1150), -300);  // the nearest: 11
}

TEST(Loudness, OfAQuietPassageDoesNotCountTheLoudOnes) {
  // A tone of 1 kHz at -23 dBFS on both sides is -23 LUFS, so its peak is at 10^((L + 3.01)/20).
  const auto size = [](double lufs) { return std::pow(10, lufs / 20); };
  const SoundFile file("passage", 9, both([&](std::int64_t i) {
                         const bool quiet = i >= 3 * kRate && i < 6 * kRate;
                         return size(quiet ? -26 : -10) * sine(1000, i);
                       }));
  const auto data = editor::measure_loudness(file.path());
  EXPECT_NEAR(editor::loudness_of(data, 3000, 6000).value() / 10.0, -26.0, 0.3);
}

}  // namespace
