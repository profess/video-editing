// Exporting small projects and reading the files back.
#include <gtest/gtest.h>
#include <unistd.h>

#include <QGuiApplication>
#include <algorithm>
#include <cmath>
#include <fstream>
#include <thread>

#include "analysis/loudness.hpp"
#include "engine/drawing/offscreen.hpp"
#include "engine/preview.hpp"
#include "engine/video/video_decoder.hpp"
#include "export/export_video.hpp"
#include "footage/mix_loudness.hpp"
#include "made_video.hpp"
#include "media/media_file.hpp"
#include "media/sound_reader.hpp"
#include "support.hpp"

extern "C" {
#include <libavutil/frame.h>
}

namespace {

namespace fs = std::filesystem;
using nlohmann::json;

const fs::path kMedia = fs::path(FIXTURES_DIR) / "media";
constexpr int kWidth = 320;
constexpr int kHeight = 180;

class Application : public testing::Environment {
  void SetUp() override {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    static int count = 1;
    static char name[] = "export_tests";
    static char* arguments[] = {name};
    new QGuiApplication(count, arguments);  // never deleted: Qt can't be taken down after main()
  }
};
const auto* const kApplication = testing::AddGlobalTestEnvironment(new Application);

editor::AssetInfo info(const std::string& name) {
  const editor::MediaFacts facts = editor::probe(kMedia / name);
  return {.id = name,
          .duration_ms = facts.duration_ms,
          .width = facts.width,
          .height = facts.height,
          .fps_num = facts.fps_num,
          .fps_den = std::max(facts.fps_den, 1),
          .has_audio = facts.has_audio,
          .original_filename = name,
          .has_video = facts.has_video,
          .is_still = facts.is_still,
          .transparent_permille = facts.transparent_permille};
}

class Export : public testing::Test {
 protected:
  void SetUp() override {
    folder = fs::temp_directory_path() / ("export-test-" + std::to_string(getpid()));
    fs::remove_all(folder);
    fs::create_directories(folder);
    for (const char* name : {"footage.mkv", "rotated.mp4", "sound.m4a", "tone.m4a"}) {
      request.assets.push_back(info(name));
      request.files[name] = kMedia / name;
    }
    request.output = folder / "film.mp4";
    // Two parts of the footage, a picture over the second, a text, and a sound from 0.5 s on.
    request.document = parse(json::parse(R"({
      "settings": {"width": 320, "height": 180, "fps": 30},
      "tracks": [
        {"kind": "video", "id": "main", "name": "Main", "muted": true, "clips": [
          {"id": "c1", "asset_id": "footage.mkv", "timeline_start_ms": 0,
           "source_in_ms": 0, "source_out_ms": 1000},
          {"id": "c2", "asset_id": "footage.mkv", "timeline_start_ms": 1000,
           "source_in_ms": 5000, "source_out_ms": 6000}]},
        {"kind": "video", "id": "upper", "name": "Upper", "muted": true, "clips": [
          {"id": "c3", "asset_id": "rotated.mp4", "timeline_start_ms": 1000,
           "source_in_ms": 0, "source_out_ms": 500}]},
        {"kind": "overlay", "id": "text", "name": "Text", "items": [
          {"id": "t1", "text": "Hi", "timeline_start_ms": 500, "duration_ms": 1000}]},
        {"kind": "audio", "id": "audio", "name": "Audio", "clips": [
          {"id": "c4", "asset_id": "sound.m4a", "timeline_start_ms": 500,
           "source_in_ms": 0, "source_out_ms": 1500}]}]})"));
  }
  void TearDown() override { fs::remove_all(folder); }

  fs::path folder;
  editor::ExportRequest request;
};

double difference(const QByteArray& a, const QByteArray& b) {
  double sum = 0;
  for (qsizetype i = 0; i < a.size(); ++i) {
    if (i % 4 == 3) continue;
    sum += std::abs(static_cast<unsigned char>(a[i]) - static_cast<unsigned char>(b[i]));
  }
  return sum / (static_cast<double>(a.size()) * 3 / 4);
}

/// A push, in whose middle both pictures are seen.
TEST_F(Export, ShowsATransitionLikeThePreview) {
  editor::Clip& clip = editor::clips_of(request.document.tracks.at(0))->at(1);
  clip.transition_in = std::optional(
      editor::TransitionIn{.type = editor::TransitionType::make<"push">(), .duration_ms = 600});
  request.document.tracks.resize(1);
  ASSERT_TRUE(editor::export_video(request, [](double) { return true; }));
  editor::Offscreen screen(kWidth, kHeight);
  editor::Preview preview([] {});
  preview.set_project(request.document, request.assets, request.files);
  editor::VideoDecoder film(request.output);
  for (int number = 0; number < 42; ++number) {
    const auto picture = film.next();
    ASSERT_TRUE(picture);
    if (number < 18) continue;
    preview.show((number * 1000 + 15) / 30);
    editor::PreviewFrame shown = preview.current();
    while (!shown.exact) {
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
      shown = preview.current();
    }
    const bool mixes = std::holds_alternative<editor::TransitionPicture>(shown.layers.at(0));
    EXPECT_EQ(mixes, number >= 21 && number < 39) << number;
    const QByteArray written = screen.draw(
        {.width = kWidth,
         .height = kHeight,
         .layers = {editor::LayerPicture{editor::placed({0, 0, kWidth, kHeight}), 0, *picture}}});
    EXPECT_LT(difference(screen.draw(shown), written), 5) << "frame " << number;
  }
}

/// The file shows three still pictures, with cuts at 2 s and 4 s. The clip begins on the first cut
/// and has the second inside.
TEST_F(Export, RunsBackwards) {
  request.document.tracks.resize(1);
  auto* clips = editor::clips_of(request.document.tracks.at(0));
  clips->resize(1);
  clips->at(0).source_in_ms = 2000;
  clips->at(0).source_out_ms = 5000;
  const fs::path forwards = folder / "forwards.mp4";
  const fs::path backwards = request.output;
  request.output = forwards;
  ASSERT_TRUE(editor::export_video(request, [](double) { return true; }));
  editor::Retime turned{.duration_ms = 3000};
  turned.points = std::optional(std::vector<editor::TimePoint>{{.at_ms = 0, .source_ms = 5000},
                                                               {.at_ms = 3000, .source_ms = 2000}});
  clips->at(0).retime = turned;
  request.output = backwards;
  ASSERT_TRUE(editor::export_video(request, [](double) { return true; }));
  // Compared as drawn, since frames may be reused by the decoder.
  const auto pictures = [](const fs::path& file) {
    editor::Offscreen screen(kWidth, kHeight);
    editor::VideoDecoder film(file);
    std::vector<QByteArray> all;
    while (const auto picture = film.next()) {
      all.push_back(screen.draw({.width = kWidth,
                                 .height = kHeight,
                                 .layers = {editor::LayerPicture{
                                     editor::placed({0, 0, kWidth, kHeight}), 0, *picture}}}));
    }
    return all;
  };
  const auto first = pictures(forwards);
  const auto second = pictures(backwards);
  ASSERT_EQ(first.size(), 90U);
  ASSERT_EQ(second.size(), 90U);
  EXPECT_GT(difference(first[59], first[60]), 50);
  for (std::size_t i = 0; i < 90; ++i) {
    const double own = difference(second[i], first[89 - i]);
    EXPECT_LT(own, 5) << i;
  }
}

/// The file is silent from 1 s to 2.2 s.
TEST_F(Export, PlaysSoundBackwards) {
  request.document.tracks.resize(1);
  auto& track = request.document.tracks.at(0);
  track.visit([](auto& t) {
    if constexpr (requires { t.muted; }) t.muted = false;
  });
  auto* clips = editor::clips_of(track);
  clips->resize(1);
  clips->at(0).source_in_ms = 200;
  clips->at(0).source_out_ms = 2000;
  editor::Retime turned{.duration_ms = 1800};
  turned.points = std::optional(std::vector<editor::TimePoint>{{.at_ms = 0, .source_ms = 2000},
                                                               {.at_ms = 1800, .source_ms = 200}});
  clips->at(0).retime = turned;
  ASSERT_TRUE(editor::export_video(request, [](double) { return true; }));
  editor::SoundReader reader(request.output);
  std::vector<float> samples(1800 * 48 * 2);
  reader.read(0, samples.data(), 1800 * 48);
  const auto loud = [](float sample) { return std::abs(sample) > 0.02F; };
  const auto first = std::ranges::find_if(samples, loud) - samples.begin();
  EXPECT_NEAR(static_cast<double>(first) / 96, 1000, 30);
  const auto last = samples.rend() - std::find_if(samples.rbegin(), samples.rend(), loud);
  EXPECT_NEAR(static_cast<double>(last) / 96, 1800, 30);
}

TEST_F(Export, MatchesThePreview) {
  // An export without the effects would differ far more than an encoder does.
  auto& tracks = request.document.tracks;
  editor::Clip& clip = editor::clips_of(tracks.at(0))->at(0);
  clip.effects =
      std::optional(std::vector{editor::Effect{.type = editor::EffectType::make<"invert">()},
                                editor::Effect{.type = editor::EffectType::make<"wave">()}});
  const editor::Mask left{.areas = {{.shape = editor::MaskShape::make<"rectangle">(),
                                     .places = {{.x = 250, .height = 1000}}}}};
  const editor::Mask middle{.areas = {{.shape = editor::MaskShape::make<"ellipse">(),
                                       .places = {{.width = 900, .height = 900}}}}};
  clip.effects.value()->at(0).mask = std::optional(left);
  clip.mask = std::optional(middle);
  double progress = 0;
  ASSERT_TRUE(editor::export_video(request, [&](double now) {
    EXPECT_GE(now, progress);
    progress = now;
    return true;
  }));
  EXPECT_EQ(progress, 1);
  const editor::MediaFacts facts = editor::probe(request.output);
  EXPECT_EQ(facts.width, kWidth);
  EXPECT_EQ(facts.height, kHeight);
  EXPECT_EQ(facts.fps_num / facts.fps_den, 30);
  EXPECT_NEAR(static_cast<double>(facts.duration_ms), 2000, 25);
  EXPECT_TRUE(facts.has_audio);
  const auto times = editor::VideoDecoder::all_times(request.output);
  ASSERT_EQ(times.size(), 60U);

  editor::Offscreen screen(kWidth, kHeight);
  editor::Preview preview([] {});
  preview.set_project(request.document, request.assets, request.files);
  editor::VideoDecoder film(request.output);
  for (int number = 0; number < 60; ++number) {
    const auto picture = film.next();
    ASSERT_TRUE(picture);
    preview.show(number * 1000 / 30 + (number % 3 ? 1 : 0));
    editor::PreviewFrame shown = preview.current();
    while (!shown.exact) {
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
      shown = preview.current();
    }
    const QByteArray expected = screen.draw(shown);
    const QByteArray written = screen.draw(
        {.width = kWidth,
         .height = kHeight,
         .layers = {editor::LayerPicture{editor::placed({0, 0, kWidth, kHeight}), 0, *picture}}});
    EXPECT_LT(difference(expected, written), 5) << "frame " << number;
  }

  // The sound sits at its place, to the sample but for the encoder's losses.
  editor::SoundReader written(request.output);
  editor::SoundReader source(kMedia / "sound.m4a");
  constexpr std::int64_t kStart = editor::SoundReader::kRate / 2;
  std::vector<float> heard(static_cast<std::size_t>(kStart) * 6);
  std::vector<float> expected(static_cast<std::size_t>(kStart) * 6);
  written.read(kStart, heard.data(), kStart * 3);
  source.read(0, expected.data(), kStart * 3);
  double error = 0;
  double loudness = 0;
  for (std::size_t i = 0; i < heard.size(); ++i) {
    error += std::pow(heard[i] - expected[i], 2);
    loudness += std::pow(expected[i], 2);
  }
  EXPECT_LT(error, loudness * 0.02);
  std::vector<float> before(static_cast<std::size_t>(kStart));
  written.read(0, before.data(), kStart / 2);
  EXPECT_TRUE(std::ranges::all_of(before, [](float s) { return std::abs(s) < 0.001F; }));
}

TEST_F(Export, ShowsPicturesLikeThePreview) {
  for (const char* name : {"half_red.png", "turned.jpg"}) {
    request.assets.push_back(info(name));
    request.files[name] = kMedia / name;
  }
  request.document = parse(json::parse(R"({
    "settings": {"width": 320, "height": 180, "fps": 30},
    "tracks": [
      {"kind": "video", "id": "main", "name": "Main", "clips": [
        {"id": "c1", "asset_id": "turned.jpg", "timeline_start_ms": 0, "fit": "cover",
         "source_in_ms": -2000, "source_out_ms": -1000}]},
      {"kind": "video", "id": "upper", "name": "Upper", "clips": [
        {"id": "c2", "asset_id": "half_red.png", "timeline_start_ms": 0, "fit": "stretch",
         "source_in_ms": 0, "source_out_ms": 500}]},
      {"kind": "overlay", "id": "shapes", "name": "Shapes", "shapes": [
        {"id": "s1", "shape": "rectangle", "timeline_start_ms": 0, "duration_ms": 1000,
         "style": {"y_percent": 40, "width_percent": 100, "height_percent": 20,
                   "color": "#00FF00", "reveal": "right"}}]}]})"));
  ASSERT_TRUE(editor::export_video(request, [](double) { return true; }));
  ASSERT_EQ(editor::VideoDecoder::all_times(request.output).size(), 30U);
  editor::Offscreen screen(kWidth, kHeight);
  editor::Preview preview([] {});
  preview.set_project(request.document, request.assets, request.files);
  editor::VideoDecoder film(request.output);
  const auto pixel = [](const QByteArray& bytes, int x, int y) {
    const auto* p =
        reinterpret_cast<const unsigned char*>(bytes.constData()) + 4 * (y * kWidth + x);
    return std::array<int, 3>{p[0], p[1], p[2]};
  };
  for (int number = 0; number < 30; ++number) {
    const auto picture = film.next();
    ASSERT_TRUE(picture);
    preview.show(number * 1000 / 30 + (number % 3 ? 1 : 0));
    editor::PreviewFrame shown = preview.current();
    while (!shown.exact) {
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
      shown = preview.current();
    }
    const QByteArray written = screen.draw(
        {.width = kWidth,
         .height = kHeight,
         .layers = {editor::LayerPicture{editor::placed({0, 0, kWidth, kHeight}), 0, *picture}}});
    const QByteArray expected = screen.draw(shown);
    EXPECT_LT(difference(expected, written), 4) << "frame " << number;
    if (number == 5) {  // red over blue, and white
      const auto corner = pixel(expected, 10, 10);
      EXPECT_NEAR(corner[0], 128, 3);
      EXPECT_NEAR(corner[2], 127, 3);
      EXPECT_NEAR(pixel(expected, 300, 130)[0], 255, 1);
      EXPECT_EQ(pixel(expected, 20, 170), (std::array{0, 255, 0}));  // 6 of 30: to 64
      EXPECT_NEAR(pixel(expected, 70, 170)[0], 255, 1);
    }
    if (number == 20) EXPECT_NEAR(pixel(expected, 10, 10)[2], 254, 3);
  }
}

TEST_F(Export, FollowsSpeedVolumeAndMute) {
  // Frame n of the film is frame 30 + 2n of the footage, and the sound has half its volume.
  request.document = parse(json::parse(R"({
    "settings": {"width": 320, "height": 180, "fps": 30},
    "tracks": [
      {"kind": "video", "id": "main", "name": "Main", "clips": [
        {"id": "c1", "asset_id": "footage.mkv", "timeline_start_ms": 0, "source_in_ms": 1000,
         "source_out_ms": 3000, "muted": true,
         "retime": {"speed_percent": 200, "duration_ms": 1000}}]},
      {"kind": "audio", "id": "audio", "name": "Audio", "clips": [
        {"id": "c2", "asset_id": "sound.m4a", "timeline_start_ms": 0,
         "source_in_ms": 0, "source_out_ms": 1000, "volume_percent": 50}]}]})"));
  ASSERT_TRUE(editor::export_video(request, [](double) { return true; }));

  editor::Offscreen screen(kWidth, kHeight);
  const auto drawn = [&](const editor::Picture& picture) {
    return screen.draw(
        {.width = kWidth,
         .height = kHeight,
         .layers = {editor::LayerPicture{editor::placed({0, 0, kWidth, kHeight}), 0, picture}}});
  };
  editor::VideoDecoder film(request.output);
  editor::VideoDecoder footage(kMedia / "footage.mkv");
  for (int skipped = 0; skipped < 30; ++skipped) ASSERT_TRUE(footage.next());
  for (int number = 0; number < 30; ++number) {
    const auto written = film.next();
    const auto expected = footage.next();
    ASSERT_TRUE(footage.next());
    ASSERT_TRUE(written && expected);
    EXPECT_LT(difference(drawn(*expected), drawn(*written)), 5) << "frame " << number;
  }
  EXPECT_FALSE(film.next());

  editor::SoundReader written(request.output);
  editor::SoundReader source(kMedia / "sound.m4a");
  std::vector<float> heard(40'000);
  std::vector<float> expected(40'000);
  written.read(10'000, heard.data(), 20'000);
  source.read(10'000, expected.data(), 20'000);
  double error = 0;
  double loudness = 0;
  for (std::size_t i = 0; i < heard.size(); ++i) {
    error += std::pow(heard[i] - expected[i] / 2, 2);
    loudness += std::pow(expected[i] / 2, 2);
  }
  EXPECT_GT(loudness, 0);
  EXPECT_LT(error, loudness * 0.02);
}

TEST_F(Export, IsAsLoudAsEstimated) {
  request.document = parse(json::parse(R"({
    "settings": {"width": 320, "height": 180, "fps": 30},
    "sound": {"volume_percent": 80},
    "tracks": [
      {"kind": "video", "id": "main", "name": "Main", "clips": [
        {"id": "c1", "asset_id": "footage.mkv", "timeline_start_ms": 0,
         "source_in_ms": 0, "source_out_ms": 7000}]},
      {"kind": "audio", "id": "audio", "name": "Audio", "volume_percent": 50, "clips": [
        {"id": "c2", "asset_id": "sound.m4a", "timeline_start_ms": 2000,
         "source_in_ms": 0, "source_out_ms": 3000}]}]})"));
  ASSERT_TRUE(editor::export_video(request, [](double) { return true; }));
  editor::FootageIndexes indexes;
  for (const char* name : {"footage.mkv", "sound.m4a"}) {
    indexes[name].layers.loudness = editor::Layer<editor::LoudnessData>{
        .status = editor::LayerStatus::ready, .data = editor::measure_loudness(kMedia / name)};
  }
  const auto estimate = editor::mix_loudness(request.document, indexes);
  ASSERT_TRUE(estimate);
  EXPECT_NEAR(*estimate, editor::measure_loudness(request.output).whole_db10, 15);
}

TEST_F(Export, StopsWhenToldAndLeavesTheOldFile) {
  std::ofstream(request.output) << "old";
  int calls = 0;
  EXPECT_FALSE(editor::export_video(request, [&](double) { return ++calls < 10; }));
  EXPECT_EQ(read_file(request.output), "old");
  EXPECT_EQ(std::distance(fs::directory_iterator(folder), {}), 1);
}

TEST_F(Export, NamesTheFileThatCannotBeRead) {
  request.files["rotated.mp4"] = kMedia / "sound.m4a";
  try {
    editor::export_video(request, [](double) { return true; });
    FAIL();
  } catch (const std::runtime_error& error) {
    EXPECT_TRUE(std::string(error.what()).starts_with("rotated.mp4: ")) << error.what();
  }
  EXPECT_TRUE(fs::is_empty(folder));
}

TEST_F(Export, SaysWhenItCannotWriteThere) {
  request.output = folder / "nowhere" / "film.mp4";
  EXPECT_THROW(editor::export_video(request, [](double) { return true; }), std::runtime_error);
}

TEST_F(Export, KeepsASteadyToneSteadyInACrossfade) {
  // The second clip goes on where the first one ends, so both play the same while they overlap.
  request.document = parse(json::parse(R"({
    "settings": {"width": 320, "height": 180, "fps": 30},
    "tracks": [
      {"kind": "video", "id": "main", "name": "Main", "clips": []},
      {"kind": "audio", "id": "audio", "name": "Audio", "clips": [
        {"id": "c1", "asset_id": "tone.m4a", "timeline_start_ms": 0,
         "source_in_ms": 2000, "source_out_ms": 3000},
        {"id": "c2", "asset_id": "tone.m4a", "timeline_start_ms": 1000,
         "source_in_ms": 3000, "source_out_ms": 4000,
         "transition_in": {"type": "crossfade", "duration_ms": 600}}]}]})"));
  ASSERT_TRUE(editor::export_video(request, [](double) { return true; }));
  editor::SoundReader written(request.output);
  editor::SoundReader source(kMedia / "tone.m4a");
  constexpr std::int64_t kFrom = 24'000;  // half a second before the cut to half a second after
  constexpr std::int64_t kCount = 48'000;
  std::vector<float> heard(kCount * 2);
  std::vector<float> expected(kCount * 2);
  written.read(kFrom, heard.data(), kCount);
  source.read(96'000 + kFrom, expected.data(), kCount);
  double error = 0;
  double loudness = 0;
  for (std::size_t i = 0; i < heard.size(); ++i) {
    error += std::pow(heard[i] - expected[i], 2);
    loudness += std::pow(expected[i], 2);
  }
  EXPECT_GT(loudness, 0);
  EXPECT_LT(error, loudness * 0.02);
}

// --- files made from originals (plan 29) ---

class ExportMade : public Export {
 protected:
  static int shade(int picture) { return 30 + picture % 8 * 10; }

  void SetUp() override {
    Export::SetUp();
    request.files["a"] = write_gray_video(folder / "a.mp4", 192, 108, {30, 1}, 360,
                                          [](int i, int, int) { return shade(i); });
    made.picture = {write_gray_video(folder / "made.mp4", 192, 108, {30, 1}, 60,
                                     [](int i, int, int) { return 255 - shade(300 + i); }),
                    10'000};
    request.assets.push_back({.id = "a",
                              .duration_ms = 12'000,
                              .width = 192,
                              .height = 108,
                              .fps_num = 30,
                              .fps_den = 1,
                              .original_filename = "a.mp4",
                              .has_video = true});
  }
  /// One clip from 10.3 s on; the middle of its picture has the shade of the video.
  void show(const json& more) {
    json clip = {{"id", "c1"},
                 {"asset_id", "a"},
                 {"timeline_start_ms", 0},
                 {"source_in_ms", 10'300},
                 {"source_out_ms", 11'300}};
    clip.update(more);
    request.document =
        parse({{"settings", {{"width", 192}, {"height", 108}, {"fps", 30}}},
               {"tracks", {{{"kind", "video"}, {"id", "v"}, {"name", "V"}, {"clips", {clip}}}}}});
  }
  std::vector<int> shades() {
    std::vector<int> found;
    editor::run_filters(request.output, editor::MediaKind::video, "format=yuv420p",
                        [&](const AVFrame& frame, std::int64_t) {
                          found.push_back(frame.data[0][frame.linesize[0] * 54 + 96]);
                          return true;
                        });
    return found;
  }
  std::string refusal() {
    try {
      editor::export_video(request, [](double) { return true; });
    } catch (const std::runtime_error& error) {
      return error.what();
    }
    return "";
  }
  editor::MadeFiles made;
};

TEST_F(ExportMade, WritesTheMadePictures) {
  show({{"processing", {{"stabilise_percent", 50}}}});
  request.made["c1"] = made;
  ASSERT_EQ(refusal(), "");
  const auto written = shades();
  ASSERT_EQ(written.size(), 30U);
  for (const int frame : {0, 14, 29}) {
    EXPECT_NEAR(written[static_cast<std::size_t>(frame)], 255 - shade(309 + frame), 4) << frame;
  }
}

TEST_F(ExportMade, NeedsEveryMadeFile) {
  show({{"processing", {{"stabilise_percent", 50}}}});
  EXPECT_EQ(refusal(), "a.mp4: the improved picture of clip c1 isn't ready");
  EXPECT_FALSE(fs::exists(request.output));
  request.use_original = {"c1"};
  EXPECT_EQ(refusal(), "");
  EXPECT_NEAR(shades().at(14), shade(323), 4);
  request.use_original.clear();
  show({{"processing", {{"stabilise_percent", 50}}}, {"disabled", true}});
  EXPECT_EQ(refusal(), "");
  // Sound that can't be read would be silence.
  request.document =
      parse(json::parse(R"({"settings": {"width": 192, "height": 108, "fps": 30}, "tracks": [
    {"kind": "video", "id": "v", "name": "V", "clips": []},
    {"kind": "audio", "id": "s", "name": "S", "clips": [
      {"id": "c2", "asset_id": "tone.m4a", "timeline_start_ms": 0, "source_in_ms": 0,
       "source_out_ms": 1000, "processing": {"isolate_voice_percent": 50}}]}]})"));
  EXPECT_EQ(refusal(), "tone.m4a: the improved sound of clip c2 isn't ready");
  request.made["c2"].sound = {folder / "no.m4a", 0};
  EXPECT_TRUE(refusal().starts_with("tone.m4a: "));
}

/// A clip with the outline of its persons: column n % 8 of outline n is white (plan 31).
class ExportPerson : public ExportMade {
 protected:
  void SetUp() override {
    ExportMade::SetUp();
    outline = write_gray_video(
        folder / "outline.mp4", 96, 96, {30, 1}, 360,
        [](int i, int x, int) { return x / 12 == i % 8 ? 235 : 16; }, true);
    show({{"mask", {{"areas", {{{"shape", "person"}, {"places", json::array()}}}}}}});
  }
  /// Each frame shows the picture that `number` says, and of it only the column of its outline.
  void expect_pictures(const std::function<int(int)>& number) {
    int frame = 0;
    editor::run_filters(
        request.output, editor::MediaKind::video, "format=yuv420p",
        [&](const AVFrame& picture, std::int64_t) {
          const int shown = number(frame);
          // The clip's picture is 192 wide, so a column is 24.
          for (int column = 0; column < 8; ++column) {
            const int luma = picture.data[0][picture.linesize[0] * 54 + column * 24 + 12];
            EXPECT_NEAR(luma, column == shown % 8 ? shade(shown) : 16, 5) << frame << " " << column;
          }
          ++frame;
          return true;
        });
    EXPECT_EQ(frame, 30);
  }
  fs::path outline;
};

TEST_F(ExportPerson, CutsEveryPictureWithItsOwnOutline) {
  request.made["c1"].person = {outline, 0};
  const fs::path moved = folder / "moved.mp4";
  // Opened once: after the first frames the file is gone.
  ASSERT_TRUE(editor::export_video(request, [&](double done) {
    if (done > 0.1 && fs::exists(outline)) fs::rename(outline, moved);
    return true;
  }));
  EXPECT_TRUE(fs::exists(moved));
  expect_pictures([](int frame) { return 309 + frame; });
}

TEST_F(ExportPerson, FollowsAClipBackwards) {
  request.made["c1"].person = {outline, 0};
  editor::Retime turned{.duration_ms = 1000};
  turned.points = std::optional(std::vector<editor::TimePoint>{
      {.at_ms = 0, .source_ms = 11'300}, {.at_ms = 1000, .source_ms = 10'300}});
  editor::clips_of(request.document.tracks.at(0))->at(0).retime = turned;
  ASSERT_EQ(refusal(), "");
  expect_pictures([](int frame) { return 338 - frame; });
}

TEST_F(ExportPerson, IsRefusedWithoutAnOutline) {
  EXPECT_EQ(refusal(), "a.mp4: the person in clip c1 isn't cut out yet");
  request.use_original = {"c1"};  // would show the background
  EXPECT_EQ(refusal(), "a.mp4: the person in clip c1 isn't cut out yet");
  EXPECT_FALSE(fs::exists(request.output));
  const fs::path broken = folder / "broken.mp4";
  std::ofstream(broken) << "this is no video";
  request.made["c1"].person = {broken, 0};
  EXPECT_TRUE(refusal().starts_with("a.mp4: "));
  // Nobody is there: the clip isn't to be seen, and that is no error.
  request.made["c1"].person = {
      write_gray_video(
          folder / "black.mp4", 96, 96, {30, 1}, 360, [](int, int, int) { return 16; }, true),
      0, true};
  EXPECT_EQ(refusal(), "");
  EXPECT_NEAR(shades().at(14), 16, 2);
}

TEST_F(ExportMade, RefusesSmoothMotionThatCannotBeMade) {
  const json slow = {{"speed_percent", 50}, {"duration_ms", 2000}};
  show({{"retime", slow}, {"processing", {{"smooth_motion", true}}}});
  request.use_original = {"c1"};
  const std::string reason =
      "smooth slow motion needs macOS 15.4; switch it off for 1 clip to export";
  EXPECT_EQ(refusal(), reason);
  show({{"retime", slow}});
  EXPECT_EQ(refusal(), "");
  show({{"processing", {{"smooth_motion", true}}}});  // at full speed it changes nothing
  request.use_original.clear();
  EXPECT_EQ(refusal(), "");
}

}  // namespace
