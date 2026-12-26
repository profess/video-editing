// Exporting small projects and reading the files back.
#include <gtest/gtest.h>
#include <unistd.h>

#include <QGuiApplication>
#include <algorithm>
#include <cmath>
#include <thread>

#include "engine/drawing/offscreen.hpp"
#include "engine/preview.hpp"
#include "engine/video/video_decoder.hpp"
#include "export/export_video.hpp"
#include "media/media_file.hpp"
#include "media/sound_reader.hpp"
#include "support.hpp"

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
          .has_video = facts.has_video};
}

class Export : public testing::Test {
 protected:
  void SetUp() override {
    folder = fs::temp_directory_path() / ("export-test-" + std::to_string(getpid()));
    fs::remove_all(folder);
    fs::create_directories(folder);
    for (const char* name : {"footage.mkv", "rotated.mp4", "sound.m4a"}) {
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

TEST_F(Export, MatchesThePreview) {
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
    const QByteArray written =
        screen.draw({.width = kWidth,
                     .height = kHeight,
                     .layers = {editor::LayerPicture{{0, 0, kWidth, kHeight}, 0, *picture}}});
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

}  // namespace
