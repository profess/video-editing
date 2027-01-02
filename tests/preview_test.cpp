// The sound reader, the mixer, and the project preview on the small fixture files.
#include "engine/preview.hpp"

#include <gtest/gtest.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <functional>
#include <nlohmann/json.hpp>
#include <set>
#include <thread>
#include <vector>

#include "engine/sound/mixer.hpp"
#include "engine/video/frame_times.hpp"
#include "engine/video/video_decoder.hpp"
#include "made_video.hpp"
#include "media/media_file.hpp"
#include "support.hpp"

extern "C" {
#include <libavutil/frame.h>
}

namespace {

namespace fs = std::filesystem;
using editor::Preview;
using editor::PreviewFrame;
using editor::SoundReader;
using nlohmann::json;

const fs::path kMedia = fs::path(FIXTURES_DIR) / "media";
const fs::path kFootage = kMedia / "footage.mkv";
const fs::path kSound = kMedia / "sound.m4a";
constexpr std::int64_t kRate = SoundReader::kRate;

std::vector<float> read_sound(SoundReader& reader, std::int64_t from, std::int64_t frames) {
  std::vector<float> samples(static_cast<std::size_t>(frames) * 2);
  reader.read(from, samples.data(), frames);
  return samples;
}

double largest_difference(const std::vector<float>& a, const float* b) {
  double largest = 0;
  for (std::size_t i = 0; i < a.size(); ++i) {
    largest = std::max<double>(largest, std::abs(a[i] - b[i]));
  }
  return largest;
}

/// Matroska keeps times in whole milliseconds, so a place found by seeking can be this far off.
constexpr std::int64_t kMillisecond = 48;

/// The largest difference at the best shift of up to a millisecond. `b` holds `a.size()` samples
/// and a millisecond more on both sides.
double difference_within_a_millisecond(const std::vector<float>& a, const float* b) {
  double best = 2;
  for (std::int64_t shift = -kMillisecond; shift <= kMillisecond; ++shift) {
    best = std::min(best, largest_difference(a, b + shift * 2));
  }
  return best;
}

// --- sound ---

class ReadSound : public testing::TestWithParam<fs::path> {};

/// Where the sound begins and ends must match within a millisecond, whatever the container.
std::pair<std::int64_t, std::int64_t> audible(const std::vector<float>& samples) {
  const auto loud = [](float sample) { return std::abs(sample) > 0.01F; };
  const auto first = std::ranges::find_if(samples, loud);
  const auto last = std::find_if(samples.rbegin(), samples.rend(), loud);
  return {(first - samples.begin()) / 2, (samples.rend() - last) / 2};
}

TEST_P(ReadSound, GivesTheSameAsTheAnalyzersHear) {
  const std::int64_t length = 5 * kRate;
  std::vector<float> expected(static_cast<std::size_t>(length) * 2);
  editor::run_filters(GetParam(), editor::MediaKind::audio,
                      "aresample=48000,aformat=sample_fmts=flt:channel_layouts=stereo",
                      [&](const AVFrame& block, std::int64_t) {
                        const auto* samples = reinterpret_cast<const float*>(block.data[0]);
                        for (std::int64_t i = 0; i < block.nb_samples; ++i) {
                          const std::int64_t at = block.pts + i;
                          if (at < 0 || at >= length) continue;
                          expected[static_cast<std::size_t>(at) * 2] = samples[i * 2];
                          expected[static_cast<std::size_t>(at) * 2 + 1] = samples[i * 2 + 1];
                        }
                        return true;
                      });
  SoundReader reader(GetParam());
  const std::vector<float> all = read_sound(reader, 0, length);
  const auto [first, last] = audible(all);
  const auto [expected_first, expected_last] = audible(expected);
  EXPECT_NEAR(first, expected_first, kMillisecond);
  EXPECT_NEAR(last, expected_last, kMillisecond);
  if (GetParam() == kSound) EXPECT_LT(largest_difference(all, expected.data()), 1e-3);
}

TEST_P(ReadSound, GivesTheSameWhereverItJumps) {
  SoundReader reader(GetParam());
  const std::int64_t length = 6 * kRate;
  std::vector<float> all(kMillisecond * 2);  // room to shift
  std::ranges::copy(read_sound(reader, 0, length), std::back_inserter(all));
  for (const std::int64_t from : {200'000LL, 5'000LL, 5'500LL, 150'000LL, 0LL, 250'000LL}) {
    const auto part = read_sound(reader, from, 3000);
    const float* expected = all.data() + (kMillisecond + from) * 2;
    if (GetParam() == kSound) {
      EXPECT_LT(largest_difference(part, expected), 0.01) << from;
    } else {
      EXPECT_LT(difference_within_a_millisecond(part, expected), 0.01) << from;
    }
  }
}

TEST_P(ReadSound, IsSilentAfterTheEnd) {
  SoundReader reader(GetParam());
  const auto samples = read_sound(reader, 3600 * kRate, 1000);
  EXPECT_TRUE(std::ranges::all_of(samples, [](float sample) { return sample == 0; }));
}

INSTANTIATE_TEST_SUITE_P(Media, ReadSound, testing::Values(kFootage, kSound),
                         [](const auto& info) { return info.param.stem().string(); });

TEST(Mixer, AddsClipsAtTheirPlaces) {
  const editor::AudioPlan plan{
      .entries = {{"c1", "a", 1000, 48'000, 20'000}, {"c2", "a", 11'000, 0, 20'000}},
      .total_samples = 40'000};
  SoundReader reader(kSound);
  const auto first = read_sound(reader, 48'000, 20'000);
  const auto second = read_sound(reader, 0, 20'000);
  std::vector<float> expected(80'000);
  for (std::size_t i = 0; i < first.size(); ++i) {
    expected[2'000 + i] += first[i];
    expected[22'000 + i] += second[i];
  }
  for (float& sample : expected) sample = std::clamp(sample, -1.0F, 1.0F);

  editor::Mixer mixer(plan, {{"a", kSound}});
  std::vector<float> mixed;
  std::vector<float> block(1'000);
  for (std::int64_t at = 0; at < 40'000; at += 500) {
    mixer.render(at, block.data(), 500);
    mixed.insert(mixed.end(), block.begin(), block.end());
  }
  EXPECT_LT(largest_difference(mixed, expected.data()), 0.01);
}

TEST(Mixer, FollowsAnAnimatedVolume) {
  // From full volume to none in a quarter of a second: 12,000 samples.
  editor::AudioPlanEntry entry{"c1", "a", 0, 48'000, 20'000};
  SoundReader reader(kSound);
  const auto source = read_sound(reader, 48'000, 20'000);
  entry.volume = {{.at_ms = 1000, .value = 100, .easing = {}},
                  {.at_ms = 1250, .value = 0, .easing = {}}};
  editor::Mixer mixer({.entries = {entry}, .total_samples = 20'000}, {{"a", kSound}});
  std::vector<float> mixed(40'000);
  for (std::int64_t at = 0; at < 20'000; at += 500) mixer.render(at, &mixed[at * 2], 500);
  for (const auto& [at, gain] : std::vector<std::pair<std::size_t, double>>{
           {0, 1}, {3'000, 0.75}, {6'100, 0.4917}, {9'000, 0.25}, {15'000, 0}}) {
    for (std::size_t i = at * 2; i < at * 2 + 20; ++i) {
      EXPECT_NEAR(mixed[i], source[i] * gain, 0.003) << i;
    }
  }
}

TEST(Mixer, AppliesVolumeAndFades) {
  editor::AudioPlanEntry entry{"c1", "a", 0, 48'000, 20'000};
  SoundReader reader(kSound);
  const auto source = read_sound(reader, 48'000, 20'000);
  entry.gain = 0.5;
  entry.fade_in_samples = 4'000;
  entry.fade_out_samples = 8'000;
  editor::Mixer mixer({.entries = {entry}, .total_samples = 20'000}, {{"a", kSound}});
  std::vector<float> mixed(40'000);
  for (std::int64_t at = 0; at < 20'000; at += 500) mixer.render(at, &mixed[at * 2], 500);
  for (const auto& [at, gain] : std::vector<std::pair<std::size_t, double>>{
           {0, 0}, {1'000, 0.125}, {2'000, 0.25}, {8'000, 0.5}, {16'000, 0.25}, {19'000, 0.0625}}) {
    for (std::size_t i = at * 2; i < at * 2 + 40; ++i) {
      EXPECT_NEAR(mixed[i], source[i] * gain, 0.003) << i;
    }
  }
}

TEST(Mixer, IsSilentWithoutAFile) {
  editor::Mixer mixer(
      {.entries = {{"c1", "a", 0, 0, 100}, {"c2", "b", 0, 0, 100}}, .total_samples = 100},
      {{"b", kMedia / "nothing.mp4"}});
  std::vector<float> block(200, 1.0F);
  mixer.render(0, block.data(), 100);
  EXPECT_TRUE(std::ranges::all_of(block, [](float sample) { return sample == 0; }));
}

/// A sound of half a second that always has the same value.
fs::path steady_sound(const fs::path& path, float value) {
  editor::MadeSoundWriter writer(path);
  const std::vector<float> samples(48'000, value);
  writer.add(samples.data(), 24'000);
  writer.finish();
  return path;
}

TEST(Mixer, TakesTheMadeSoundOfAClip) {
  const fs::path made = steady_sound(
      fs::temp_directory_path() / ("mixer-" + std::to_string(getpid()) + ".m4a"), 0.25F);
  // c1 shows the source from 1 s on, where the made file begins. c2 has one that can't be read.
  const editor::AudioPlan plan{
      .entries = {{"c1", "a", 0, 48'000, 20'000}, {"c2", "a", 20'000, 48'000, 20'000}},
      .total_samples = 40'000};
  editor::Mixer mixer(plan, {{"a", kSound}},
                      {{"c1", {.picture = {}, .sound = editor::MadeFile{made, 900}}},
                       {"c2", {.picture = {}, .sound = editor::MadeFile{kMedia / "no.m4a", 0}}}});
  std::vector<float> mixed(80'000);
  mixer.render(0, mixed.data(), 40'000);
  fs::remove(made);
  // The file ends 400 ms after the clip's first sample.
  for (const std::size_t at : {100U, 10'000U, 19'000U}) EXPECT_NEAR(mixed[at * 2], 0.25, 1e-4);
  EXPECT_NEAR(mixed[19'500 * 2], 0, 1e-4);
  SoundReader reader(kSound);
  const auto original = read_sound(reader, 48'000, 20'000);
  EXPECT_LT(largest_difference(original, &mixed[40'000]), 0.01);
}

// --- the preview ---

const std::vector<editor::AssetInfo>& assets() {
  static const std::vector<editor::AssetInfo> all = [] {
    std::vector<editor::AssetInfo> infos;
    for (const char* name : {"footage.mkv", "rotated.mp4", "half_red.png", "opaque.png"}) {
      const editor::MediaFacts facts = editor::probe(kMedia / name);
      infos.push_back({.id = name,
                       .duration_ms = facts.duration_ms,
                       .width = facts.width,
                       .height = facts.height,
                       .fps_num = facts.fps_num,
                       .fps_den = facts.fps_den,
                       .has_audio = facts.has_audio,
                       .has_video = facts.has_video,
                       .is_still = facts.is_still,
                       .transparent_permille = facts.transparent_permille});
    }
    return infos;
  }();
  return all;
}

const editor::MediaFiles kFiles = {{"footage.mkv", kFootage},
                                   {"rotated.mp4", kMedia / "rotated.mp4"},
                                   {"half_red.png", kMedia / "half_red.png"},
                                   {"opaque.png", kMedia / "opaque.png"}};

json clip(const std::string& id, const std::string& asset, int start, int in, int out) {
  return {{"id", id},
          {"asset_id", asset},
          {"timeline_start_ms", start},
          {"source_in_ms", in},
          {"source_out_ms", out}};
}

/// One video track per list of clips, bottom to top, 320 x 180 at 30 fps like the footage.
editor::ProjectDocument document(const std::vector<json>& tracks) {
  json result = {{"settings", {{"width", 320}, {"height", 180}, {"fps", 30}}},
                 {"tracks", json::array()}};
  for (const json& clips : tracks) {
    const std::string id = "t" + std::to_string(result["tracks"].size());
    result["tracks"].push_back({{"kind", "video"}, {"id", id}, {"name", id}, {"clips", clips}});
  }
  return parse(result);
}

PreviewFrame wait_for_exact(Preview& preview) {
  PreviewFrame frame = preview.current();
  for (int tries = 0; tries < 5000 && !frame.exact; ++tries) {
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
    frame = preview.current();
  }
  EXPECT_TRUE(frame.exact);
  return frame;
}

std::int64_t picture_us(const PreviewFrame& frame, std::size_t layer = 0) {
  return std::get<editor::LayerPicture>(frame.layers.at(layer)).picture.us;
}

/// The time of the picture that belongs to a frame of the footage.
std::int64_t footage_us(std::int64_t frame) {
  static const auto times = editor::VideoDecoder::all_times(kFootage);
  const std::int64_t us = editor::frame_time_us(frame, {30, 1});
  return std::ranges::min(times, {}, [&](std::int64_t time) { return std::abs(time - us); });
}

TEST(Preview, ShowsTheRightFramesAcrossACut) {
  Preview preview([] {});
  preview.set_project(document({{clip("c1", "footage.mkv", 0, 0, 1000),
                                 clip("c2", "footage.mkv", 1000, 5000, 6000)}}),
                      assets(), kFiles);
  for (const auto& [at, frame] : std::vector<std::pair<int, int>>{
           {0, 0}, {967, 29}, {1000, 150}, {1033, 151}, {500, 15}, {2000, 179}}) {
    preview.show(at);
    EXPECT_EQ(picture_us(wait_for_exact(preview)), footage_us(frame)) << at;
  }
}

TEST(Preview, ShowsTheRightFramesOfAFastClip) {
  Preview preview([] {});
  json fast = clip("c1", "footage.mkv", 0, 1000, 5000);
  fast["retime"] = {{"speed_percent", 200}, {"duration_ms", 2000}};
  preview.set_project(document({{fast}}), assets(), kFiles);
  for (const auto& [at, frame] :
       std::vector<std::pair<int, int>>{{0, 30}, {500, 60}, {1967, 148}}) {
    preview.show(at);
    EXPECT_EQ(picture_us(wait_for_exact(preview)), footage_us(frame)) << at;
  }
}

json with_points(json clip, const std::vector<std::vector<int>>& points) {
  clip["retime"] = {
      {"speed_percent", 100}, {"duration_ms", points.back()[0]}, {"points", json::array()}};
  for (const auto& point : points) {
    json entry = {{"at_ms", point[0]}, {"source_ms", point[1]}};
    if (point.size() > 2) entry["jump"] = true;
    clip["retime"]["points"].push_back(entry);
  }
  return clip;
}

TEST(Preview, ShowsEveryFrameBackwards) {
  Preview preview([] {});
  preview.set_project(document({{with_points(clip("c1", "footage.mkv", 0, 1000, 3000),
                                             {{0, 3000}, {2000, 1000}})}}),
                      assets(), kFiles);
  for (int frame = 0; frame < 60; ++frame) {
    preview.show((frame * 1000 + 15) / 30);
    ASSERT_EQ(picture_us(wait_for_exact(preview)), footage_us(89 - frame)) << frame;
  }
}

TEST(Preview, KeepsToItsSideOfAHardCutBackwards) {
  // The file changes from red to a pattern at picture 60, and to blue at 120.
  Preview preview([] {});
  preview.set_project(document({{with_points(clip("c1", "footage.mkv", 0, 2000, 4000),
                                             {{0, 4000}, {2000, 2000}})}}),
                      assets(), kFiles);
  for (const auto& [at, frame] : std::vector<std::pair<int, int>>{{0, 119}, {1967, 60}}) {
    preview.show(at);
    EXPECT_EQ(picture_us(wait_for_exact(preview)), footage_us(frame)) << at;
  }
}

TEST(Preview, StartsALoopAgain) {
  Preview preview([] {});
  preview.set_project(
      document({{with_points(clip("c1", "footage.mkv", 0, 1000, 2000),
                             {{0, 1000}, {1000, 2000, 1}, {1001, 1000}, {2001, 2000}})}}),
      assets(), kFiles);
  for (int frame = 0; frame < 60; ++frame) {
    preview.show((frame * 1000 + 15) / 30);
    ASSERT_EQ(picture_us(wait_for_exact(preview)), footage_us(30 + frame % 30)) << frame;
  }
}

TEST(Preview, DrawsUpperTracksOnTopAndSkipsWhatTheyHide) {
  Preview preview([] {});
  preview.set_project(
      document({{clip("c1", "footage.mkv", 0, 0, 2000)}, {clip("c2", "rotated.mp4", 0, 0, 500)}}),
      assets(), kFiles);
  PreviewFrame frame = wait_for_exact(preview);  // the upper one is upright, so it hides little
  ASSERT_EQ(frame.layers.size(), 2);
  EXPECT_EQ(picture_us(frame, 0), footage_us(0));
  EXPECT_EQ(std::get<editor::LayerPicture>(frame.layers[1]).rotation, 270);

  preview.set_project(document({{clip("c1", "footage.mkv", 0, 0, 2000)},
                                {clip("c2", "footage.mkv", 0, 3000, 4000)}}),
                      assets(), kFiles);
  frame = wait_for_exact(preview);
  ASSERT_EQ(frame.layers.size(), 1);
  EXPECT_EQ(picture_us(frame), footage_us(90));
}

/// A clip of a picture that fills the canvas.
json filling(const std::string& id, const std::string& asset, int start, int in, int out) {
  json result = clip(id, asset, start, in, out);
  result["fit"] = "stretch";
  return result;
}

TEST(Preview, ShowsWhatIsBelowATransparentPicture) {
  Preview preview([] {});
  const auto layers_under = [&](const char* picture) {
    preview.set_project(document({{clip("c1", "footage.mkv", 0, 0, 2000)},
                                  {filling("c2", picture, 0, -1000, 1000)}}),
                        assets(), kFiles);
    return wait_for_exact(preview).layers.size();
  };
  EXPECT_EQ(layers_under("half_red.png"), 2U);
  EXPECT_EQ(layers_under("opaque.png"), 1U);
  // Counts as opaque in a dissolve, but what shows through is still drawn.
  auto some = assets();
  some.at(2).transparent_permille = 5;
  preview.set_project(document({{clip("c1", "footage.mkv", 0, 0, 2000)},
                                {filling("c2", "half_red.png", 0, 0, 2000)}}),
                      some, kFiles);
  EXPECT_EQ(wait_for_exact(preview).layers.size(), 2U);
}

/// A transition from a file that is gone or broken doesn't keep the preview waiting.
TEST(Preview, PlaysATransitionWithOnePicture) {
  Preview preview([] {});
  json second = clip("c2", "footage.mkv", 1000, 5000, 6000);
  second["transition_in"] = {{"type", "push"}, {"duration_ms", 600}};
  const auto project = document({{clip("c1", "opaque.png", 0, 0, 1000), second}});
  preview.set_project(project, assets(), kFiles);
  preview.show(1000);
  const auto both = std::get<editor::TransitionPicture>(wait_for_exact(preview).layers.at(0));
  EXPECT_TRUE(both.before);
  EXPECT_EQ(both.after->picture.us, footage_us(150));
  editor::MediaFiles gone = kFiles;
  gone.erase("opaque.png");
  for (const auto& files : {gone, [] {
                              editor::MediaFiles broken = kFiles;
                              broken["opaque.png"] = kMedia / "not_a_picture.png";
                              return broken;
                            }()}) {
    Preview other([] {});
    other.set_project(project, assets(), files);
    other.show(1000);
    PreviewFrame frame = wait_for_exact(other);
    const auto one = std::get<editor::TransitionPicture>(frame.layers.at(0));
    EXPECT_TRUE(frame.complete);
    EXPECT_FALSE(one.before);
    EXPECT_TRUE(one.after);
  }
}

TEST(Preview, SaysWhyAPictureIsMissing) {
  Preview preview([] {});
  const auto project = document({{filling("c1", "opaque.png", 0, 0, 2000)}});
  preview.set_project(project, assets(), {{"opaque.png", kMedia / "not_a_picture.png"}});
  EXPECT_TRUE(wait_for_exact(preview).layers.empty());
  for (int i = 0; i < 2000 && preview.errors().empty(); ++i) {
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
    preview.current();
  }
  EXPECT_TRUE(preview.errors().contains("opaque.png"));
  preview.set_project(project, assets(), kFiles);  // located
  EXPECT_EQ(wait_for_exact(preview).layers.size(), 1U);
}

TEST(Preview, EndsScrubbingOnTheLastPosition) {
  Preview preview([] {});
  preview.set_project(document({{clip("c1", "footage.mkv", 0, 0, 7000)}}), assets(), kFiles);
  for (int i = 0; i < 200; ++i) {
    preview.show(i * 7919 % 7000);
    preview.current();
  }
  preview.show(4000);
  EXPECT_EQ(picture_us(wait_for_exact(preview)), footage_us(120));
}

TEST(Preview, LeavesMissingAndDamagedFilesBlack) {
  Preview preview([] {});
  const auto project = document({{clip("c1", "footage.mkv", 0, 0, 1000)}});
  preview.set_project(project, assets(), {});
  EXPECT_TRUE(wait_for_exact(preview).layers.empty());
  preview.set_project(project, assets(), {{"footage.mkv", kSound}});
  EXPECT_TRUE(wait_for_exact(preview).layers.empty());
  EXPECT_TRUE(preview.errors().contains("footage.mkv"));
  preview.set_project(project, assets(), kFiles);  // located
  EXPECT_EQ(picture_us(wait_for_exact(preview)), footage_us(0));
}

TEST(Preview, DoesNotBlockWhileOpening) {
  Preview preview([] {});
  std::vector<json> tracks(4, json::array());
  for (int i = 0; i < 40; ++i) {
    tracks[static_cast<std::size_t>(i % 4)].push_back(
        clip("c" + std::to_string(i), "footage.mkv", i / 4 * 500, 100 * i, 100 * i + 500));
  }
  preview.set_project(document(tracks), assets(), kFiles);
  for (int at = 0; at < 5000; at += 250) {
    const auto before = std::chrono::steady_clock::now();
    preview.show(at);
    const PreviewFrame frame = preview.current();
    EXPECT_LT(std::chrono::steady_clock::now() - before, std::chrono::milliseconds(20));
  }
  wait_for_exact(preview);
}

TEST(Preview, ReadsAPictureBeforeItBegins) {
  Preview preview([] {});
  preview.set_project(
      document({{clip("c1", "footage.mkv", 0, 0, 700), filling("c2", "opaque.png", 700, 0, 3000)}}),
      assets(), kFiles);
  wait_for_exact(preview);
  try {
    preview.play();
  } catch (const std::runtime_error&) {
    GTEST_SKIP() << "this machine has no sound output";
  }
  const auto start = std::chrono::steady_clock::now();
  int held = 0;
  while (preview.position() < 900) {
    ASSERT_LT(std::chrono::steady_clock::now() - start, std::chrono::seconds(10));
    if (!preview.current().complete) ++held;
    std::this_thread::sleep_for(std::chrono::milliseconds(8));
  }
  EXPECT_EQ(held, 0);
}

TEST(Preview, PlaysWithTheSoundAsItsClock) {
  Preview preview([] {});
  preview.set_project(document({{clip("c1", "footage.mkv", 0, 0, 700),
                                 clip("c2", "footage.mkv", 700, 5000, 7000)}}),
                      assets(), kFiles);
  wait_for_exact(preview);
  try {
    preview.play();
  } catch (const std::runtime_error&) {
    GTEST_SKIP() << "this machine has no sound output";
  }
  std::set<std::int64_t> shown;
  std::set<std::int64_t> due;  // a slow machine looks too rarely to see every picture
  const auto start = std::chrono::steady_clock::now();
  int held = 0;
  while (preview.position() < 1500) {
    ASSERT_LT(std::chrono::steady_clock::now() - start, std::chrono::seconds(10));
    due.insert(preview.position() * 30 / 1000);
    const PreviewFrame frame = preview.current();
    if (!frame.complete) ++held;
    if (!frame.layers.empty()) shown.insert(picture_us(frame));
    std::this_thread::sleep_for(std::chrono::milliseconds(8));
  }
  EXPECT_FALSE(preview.falling_behind());
  preview.pause();
  EXPECT_NEAR(static_cast<double>(preview.position()), 1500, 100);
  EXPECT_EQ(held, 0);  // the second clip was open before it began
  EXPECT_GE(due.size(), 15U);
  EXPECT_GE(shown.size() * 10, due.size() * 9);  // of 45
}

// --- files made from originals ---

/// The brightness in the middle of the only layer.
int shade_of(const PreviewFrame& frame) {
  const auto& pixels = std::get<editor::LayerPicture>(frame.layers.at(0)).picture.pixels;
  CVPixelBufferLockBaseAddress(pixels.get(), kCVPixelBufferLock_ReadOnly);
  const auto* luma =
      static_cast<const std::uint8_t*>(CVPixelBufferGetBaseAddressOfPlane(pixels.get(), 0));
  const int shade = luma[CVPixelBufferGetBytesPerRowOfPlane(pixels.get(), 0) * 54 + 96];
  CVPixelBufferUnlockBaseAddress(pixels.get(), kCVPixelBufferLock_ReadOnly);
  return shade;
}

class MadePreview : public testing::Test {
 protected:
  static int shade(int picture) { return 30 + picture % 8 * 10; }

  void SetUp() override {
    folder = fs::temp_directory_path() / ("preview-test-" + std::to_string(getpid()));
    fs::create_directories(folder);
    // Each picture has its own shade. The made file begins at 10 s and is inverted.
    original = write_gray_video(folder / "original.mp4", 192, 108, {30, 1}, 360,
                                [](int i, int, int) { return shade(i); });
    made = {write_gray_video(folder / "made.mp4", 192, 108, {30, 1}, 60,
                             [](int i, int, int) { return 255 - shade(300 + i); }),
            10'000};
    info = {.id = "a",
            .duration_ms = 12'000,
            .width = 192,
            .height = 108,
            .fps_num = 30,
            .fps_den = 1,
            .original_filename = "original.mp4",
            .has_video = true};
  }
  void TearDown() override { fs::remove_all(folder); }

  fs::path folder;
  fs::path original;
  editor::MadeFile made;
  editor::AssetInfo info;
};

TEST_F(MadePreview, ShowsTheRightPictures) {
  Preview preview([] {});
  const auto project = document({{clip("c1", "a", 0, 10'300, 11'600)}});
  const auto shown = [&](editor::Ms at) {
    preview.show(at);
    return shade_of(wait_for_exact(preview));
  };
  preview.set_project(project, {info}, {{"a", original}}, {{"c1", {.picture = made, .sound = {}}}});
  for (const int frame : {0, 19, 38}) {
    EXPECT_NEAR(shown(frame * 1000 / 30 + 1), 255 - shade(309 + frame), 2) << frame;
  }
  preview.set_project(project, {info}, {{"a", original}});
  EXPECT_NEAR(shown(634), shade(328), 2);
  // One that can't be read: the original.
  preview.set_project(
      project, {info}, {{"a", original}},
      {{"c1", {.picture = editor::MadeFile{folder / "no.mp4", 10'000}, .sound = {}}}});
  EXPECT_NEAR(shown(634), shade(328), 2);
}

TEST_F(MadePreview, ShowsThePicturesInBetween) {
  // At half the speed each picture of the original lasts two frames. The made file has one more
  // between every two.
  const editor::MadeFile smooth{write_gray_video(folder / "smooth.mp4", 192, 108, {60, 1}, 120,
                                                 [](int i, int, int) { return 30 + i % 16 * 10; }),
                                10'000};
  json slow = clip("c1", "a", 0, 10'000, 11'000);
  slow["retime"] = {{"speed_percent", 50}, {"duration_ms", 2000}};
  slow["processing"] = {{"smooth_motion", true}};
  Preview preview([] {});
  preview.set_project(document({{slow}}), {info}, {{"a", original}},
                      {{"c1", {.picture = smooth, .sound = {}}}});
  for (const int frame : {0, 1, 2, 3, 30, 31, 58, 59}) {
    preview.show(frame * 1000 / 30 + 1);
    EXPECT_NEAR(shade_of(wait_for_exact(preview)), 30 + frame % 16 * 10, 2) << frame;
  }
}

}  // namespace
