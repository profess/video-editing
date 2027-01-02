// Files made from originals (plan 29): which ones a document needs, the calm path of a camera, and
// small files made for real.
#include <gtest/gtest.h>
#include <sys/sysctl.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <fstream>
#include <functional>
#include <map>
#include <numbers>
#include <numeric>
#include <vector>

#include "document/made_needs.hpp"
#include "made_video.hpp"
#include "media/media_file.hpp"
#include "media/sound_reader.hpp"
#include "processing/camera_path.hpp"
#include "processing/made_files.hpp"
#include "processing/made_writer.hpp"
#include "processing/needed_files.hpp"
#include "processing/person.hpp"
#include "processing/picture_steps.hpp"
#include "processing/smooth_motion.hpp"
#include "support.hpp"

extern "C" {
#include <libavutil/frame.h>
#include <libavutil/pixfmt.h>
}

namespace {

namespace fs = std::filesystem;
using editor::MadeKind;
using editor::MadeRange;
using editor::Ms;
using nlohmann::json;

const fs::path kMedia = fs::path(FIXTURES_DIR) / "media";

// --- what is needed ---

editor::ProjectDocument document_with(const json& processing, const json& more = json::object(),
                                      const json& track = json::object()) {
  json clip = {{"id", "c1"},        {"asset_id", "a"},       {"timeline_start_ms", 0},
               {"source_in_ms", 0}, {"source_out_ms", 4000}, {"processing", processing}};
  clip.update(more);
  json video = {{"kind", "video"}, {"id", "v"}, {"name", "V"}, {"clips", {clip}}};
  video.update(track);
  return parse(
      {{"settings", {{"width", 1920}, {"height", 1080}, {"fps", 60}}}, {"tracks", {video}}});
}

json at_speed(int percent, int out_ms = 4000) {
  return {{"retime", {{"speed_percent", percent}, {"duration_ms", out_ms * 100 / percent}}}};
}

editor::AssetInfo asset_of(int fps_num, int fps_den) {
  return {.id = "a",
          .duration_ms = 60'000,
          .width = 1920,
          .height = 1080,
          .fps_num = fps_num,
          .fps_den = fps_den,
          .has_audio = true,
          .original_filename = "a.mp4",
          .has_video = true};
}

const editor::Clip& clip_of(const editor::ProjectDocument& document) {
  return editor::clips_of(document.tracks.at(0))->at(0);
}

TEST(Recipe, NamesWhatMattersInOrder) {
  const auto document = document_with({{"isolate_voice_percent", 80},
                                       {"stabilise_percent", 50},
                                       {"deinterlace", true},
                                       {"picture_noise_percent", 30}});
  const editor::RecipeFacts facts{.source = {30, 1}, .can_smooth_motion = true};
  EXPECT_EQ(recipe_of(clip_of(document), MadeKind::picture, facts),
            "deinterlace;noise=30;stabilise=50");
  EXPECT_EQ(recipe_of(clip_of(document), MadeKind::sound, facts), "voice=80");
}

TEST(Recipe, MakesOnlyThePicturesThatSlowMotionLacks) {
  struct Case {
    int fps_num;
    int fps_den;
    int speed;
    bool can;
    std::string expected;
  };
  for (const Case& c : std::vector<Case>{{30, 1, 100, true, ""},
                                         {240, 1, 50, true, ""},
                                         {30, 1, 50, false, ""},
                                         {60'000, 1001, 50, true, "smooth=2"},
                                         {60, 1, 40, true, "smooth=4"},
                                         {30, 1, 50, true, "smooth=4"},
                                         {30, 1, 200, true, ""}}) {
    const auto document = document_with({{"smooth_motion", true}}, at_speed(c.speed));
    EXPECT_EQ(recipe_of(clip_of(document), MadeKind::picture,
                        {.source = {c.fps_num, c.fps_den}, .can_smooth_motion = c.can}),
              c.expected)
        << c.fps_num << " at " << c.speed;
  }
}

json with_points(const json& points, int length_ms) {
  return {{"retime", {{"speed_percent", 100}, {"duration_ms", length_ms}, {"points", points}}}};
}

TEST(Recipe, CountsTheSlowestPartOfAClipWithPoints) {
  const auto point = [](int at, int source) { return json{{"at_ms", at}, {"source_ms", source}}; };
  const auto recipe = [&](const json& points, int length_ms) {
    const auto document = document_with({{"smooth_motion", true}}, with_points(points, length_ms));
    return recipe_of(clip_of(document), MadeKind::picture,
                     {.source = {60, 1}, .can_smooth_motion = true});
  };
  // 200 %, then 50 %.
  EXPECT_EQ(recipe({point(0, 0), point(1000, 2000), point(5000, 4000)}, 5000), "smooth=2");
  EXPECT_EQ(recipe({point(0, 4000), point(8000, 0)}, 8000), "smooth=2");
  // A freeze needs none.
  EXPECT_EQ(recipe({point(0, 0), point(2000, 2000), point(3000, 2000), point(5000, 4000)}, 5000),
            "");
}

TEST(MadeRange, LeavesRoomForSmallTrims) {
  struct Case {
    Ms in, out, before, after, length;
    MadeRange expected;
  };
  for (const Case& c : std::vector<Case>{{12'300, 17'800, 0, 0, 60'000, {10'000, 20'000}},
                                         {12'000, 18'000, 3000, 3000, 60'000, {0, 30'000}},
                                         {1000, 9000, 0, 0, 60'000, {0, 20'000}},
                                         {55'000, 58'000, 0, 0, 58'500, {50'000, 58'500}}}) {
    const auto document =
        document_with({{"deinterlace", true}}, {{"source_in_ms", c.in}, {"source_out_ms", c.out}});
    const MadeRange range = made_range(clip_of(document), c.before, c.after, c.length);
    EXPECT_EQ(range.start_ms, c.expected.start_ms) << c.in;
    EXPECT_EQ(range.end_ms, c.expected.end_ms) << c.in;
  }
}

TEST(MadeNeeds, LeavesOutWhatIsNeitherSeenNorHeard) {
  const json both = {{"deinterlace", true}, {"isolate_voice_percent", 100}};
  const std::vector assets = {asset_of(30, 1)};
  const auto kinds = [&](const json& more, const json& track) {
    std::string found;
    for (const auto& need : made_needs(document_with(both, more, track), assets, true)) {
      found += need.kind == MadeKind::picture ? 'p' : 's';
    }
    return found;
  };
  EXPECT_EQ(kinds(json::object(), json::object()), "ps");
  EXPECT_EQ(kinds(json::object(), {{"hidden", true}}), "s");
  EXPECT_EQ(kinds(json::object(), {{"muted", true}}), "p");
  EXPECT_EQ(kinds({{"disabled", true}}, json::object()), "");
}

TEST(MadeNeeds, FollowsTransitions) {
  // A dissolve of 2 s at twice the speed shows 2 s of source beyond the edge.
  const json clips = {{{"id", "c1"},
                       {"asset_id", "a"},
                       {"timeline_start_ms", 0},
                       {"source_in_ms", 10'000},
                       {"source_out_ms", 17'000},
                       {"retime", {{"speed_percent", 200}, {"duration_ms", 3500}}},
                       {"processing", {{"deinterlace", true}}}},
                      {{"id", "c2"},
                       {"asset_id", "a"},
                       {"timeline_start_ms", 3500},
                       {"source_in_ms", 30'000},
                       {"source_out_ms", 34'000},
                       {"transition_in", {{"type", "dissolve"}, {"duration_ms", 2000}}}}};
  const auto document =
      parse({{"settings", {{"width", 1920}, {"height", 1080}, {"fps", 60}}},
             {"tracks", {{{"kind", "video"}, {"id", "v"}, {"name", "V"}, {"clips", clips}}}}});
  const auto needs = made_needs(document, {asset_of(30, 1)}, true);
  ASSERT_EQ(needs.size(), 1U);
  EXPECT_EQ(needs[0].range.start_ms, 0);
  EXPECT_EQ(needs[0].range.end_ms, 30'000);  // 17 000 + 2000 + 2000
}

// --- persons (plan 31) ---

const json kPerson = {{"areas", {{{"shape", "person"}, {"places", json::array()}}}}};
json blur_of_background(bool enabled = true) {
  json mask = kPerson;
  mask["inverted"] = true;
  json blur = {{"type", "blur"}, {"mask", mask}};
  if (!enabled) blur["enabled"] = false;
  return blur;
}

TEST(Recipe, OfAPersonFollowsThePicture) {
  const json nothing = json::object();
  const json calm = {{"stabilise_percent", 50}};
  const auto recipe = [](const json& processing, const json& more) {
    return recipe_of(clip_of(document_with(processing, more)), MadeKind::person,
                     {.source = {30, 1}, .can_smooth_motion = true});
  };
  EXPECT_EQ(recipe(calm, nothing), "");
  EXPECT_EQ(recipe({{"deinterlace", true}}, {{"effects", {blur_of_background(false)}}}), "");
  EXPECT_EQ(recipe({{"isolate_voice_percent", 50}}, {{"mask", kPerson}}), "person=1");
  EXPECT_EQ(recipe(calm, {{"mask", kPerson}}), "stabilise=50;person=1");
  json slow = at_speed(50);
  slow["mask"] = kPerson;
  EXPECT_EQ(recipe({{"smooth_motion", true}}, slow), "smooth=4;person=1");
  // One file, however many masks have a person.
  const auto needs = made_needs(
      document_with(calm,
                    {{"mask", kPerson}, {"effects", {blur_of_background(), blur_of_background()}}}),
      {asset_of(30, 1)}, true);
  ASSERT_EQ(needs.size(), 2U);
  EXPECT_EQ(needs[0].kind, MadeKind::picture);
  EXPECT_EQ(needs[1].kind, MadeKind::person);
  EXPECT_EQ(needs[1].recipe, "stabilise=50;person=1");
}

// --- the calm path ---

constexpr double kHeight = 0.5625;
constexpr double kPixel = 1.0 / 1920;

std::vector<editor::Motion> motions_of(int count, const std::function<double(int)>& x) {
  std::vector<editor::Motion> motions(static_cast<std::size_t>(count));
  for (int i = 1; i < count; ++i) {
    motions[static_cast<std::size_t>(i)].movement.x = x(i) - x(i - 1);
  }
  return motions;
}

TEST(CalmPath, LeavesAStillCameraAlone) {
  const auto path = editor::calm_path(motions_of(300, [](int) { return 0; }), kHeight, 30, 50);
  EXPECT_DOUBLE_EQ(path.zoom, 1.125);
  ASSERT_EQ(path.corrections.size(), 300U);
  for (const auto& correction : path.corrections) EXPECT_EQ(correction.x, 0);
}

TEST(CalmPath, KeepsASteadyPan) {
  const auto path =
      editor::calm_path(motions_of(600, [](int i) { return i * 5 * kPixel; }), kHeight, 30, 50);
  for (const auto& correction : path.corrections) EXPECT_LT(std::abs(correction.x), 0.1 * kPixel);
}

TEST(CalmPath, TakesShakingAway) {
  const auto shaking = [](int i) {
    return 10 * kPixel * std::sin(2 * std::numbers::pi * 6 * i / 60);
  };
  const auto path = editor::calm_path(motions_of(900, shaking), kHeight, 60, 50);
  const int ends = 198;  // 3.3 s
  for (int i = ends; i < 900 - ends; ++i) {
    EXPECT_LT(std::abs(shaking(i) + path.corrections[static_cast<std::size_t>(i)].x), kPixel);
  }
}

TEST(CalmPath, BeginsAnewAfterAWhipAndACut) {
  // 20 % of the width in one step. Were it one part, the pictures around it would be pulled over.
  const auto step = [](int i) { return i < 150 ? 0 : 0.2; };
  auto path = editor::calm_path(motions_of(300, step), kHeight, 30, 50);
  for (const auto& correction : path.corrections) EXPECT_NEAR(correction.x, 0, 1e-12);

  auto motions = motions_of(300, [](int i) { return i < 150 ? 0 : 0.1; });
  path = editor::calm_path(motions, kHeight, 30, 50);
  EXPECT_GT(path.corrections[149].x, 0.02);
  motions[150].cut = true;
  path = editor::calm_path(motions, kHeight, 30, 50);
  for (const auto& correction : path.corrections) EXPECT_NEAR(correction.x, 0, 1e-12);
}

TEST(CalmPath, NeverShowsTheEdge) {
  // Slow and wide: more than the enlargement hides. At 1.125 the frame may move by 6.25 % of the
  // width, measured after the enlargement.
  const auto path = editor::calm_path(
      motions_of(600, [](int i) { return 0.3 * std::sin(2 * std::numbers::pi * i / 90); }), kHeight,
      30, 50);
  double largest = 0;
  for (const auto& correction : path.corrections) {
    largest = std::max(largest, std::abs(correction.x) * path.zoom);
  }
  EXPECT_LE(largest, 0.0625 + 1e-6);
  EXPECT_GT(largest, 0.04);
}

TEST(CalmPath, BearsSomeFailedPairs) {
  auto motions = motions_of(101, [](int) { return 0; });
  motions[50].failed = true;
  EXPECT_EQ(editor::calm_path(motions, kHeight, 30, 50).corrections.size(), 101U);
  for (std::size_t i = 1; i <= 20; ++i) motions[i] = {.failed = true};
  EXPECT_THROW(editor::calm_path(motions, kHeight, 30, 50), editor::MediaError);  // 21 of 100
  motions[50].failed = false;
  EXPECT_NO_THROW(editor::calm_path(motions, kHeight, 30, 50));
}

// --- files ---

bool go_on(double) { return true; }

/// The brightness of every picture of a file, without padding.
struct GrayPicture {
  std::int64_t us = 0;
  int width = 0;
  std::vector<std::uint8_t> pixels;
  double at(int x, int y) const {
    return pixels.at(static_cast<std::size_t>(y) * static_cast<std::size_t>(width) +
                     static_cast<std::size_t>(x));
  }
};

std::vector<GrayPicture> gray_pictures(const fs::path& path) {
  std::vector<GrayPicture> pictures;
  editor::run_filters(path, editor::MediaKind::video, "format=gray",
                      [&](const AVFrame& frame, std::int64_t us) {
                        GrayPicture picture{.us = us, .width = frame.width};
                        for (int y = 0; y < frame.height; ++y) {
                          const std::uint8_t* row = frame.data[0] + y * frame.linesize[0];
                          picture.pixels.insert(picture.pixels.end(), row, row + frame.width);
                        }
                        pictures.push_back(std::move(picture));
                        return true;
                      });
  return pictures;
}

double difference(const GrayPicture& a, const GrayPicture& b) {
  double sum = 0;
  for (std::size_t i = 0; i < a.pixels.size(); ++i) sum += std::abs(a.pixels[i] - b.pixels[i]);
  return sum / static_cast<double>(a.pixels.size());
}

class MadeFilesTest : public testing::Test {
 protected:
  void SetUp() override {
    folder = fs::temp_directory_path() / ("processing-test-" + std::to_string(getpid()));
    fs::remove_all(folder);
    fs::create_directories(folder);
  }
  void TearDown() override { fs::remove_all(folder); }

  fs::path video(const std::string& name, int width, int height, editor::Rate rate, int count,
                 const Shade& shade) {
    return write_gray_video(folder / name, width, height, rate, count, shade);
  }

  editor::MadeFile make(const editor::MadeRequest& request) {
    EXPECT_TRUE(cache().make(request, go_on));
    const auto found = cache().find(request);
    EXPECT_TRUE(found);
    return found.value_or(editor::MadeFile{});
  }
  editor::MadeCache& cache() {
    if (!cache_) cache_ = std::make_unique<editor::MadeCache>(folder / "made");
    return *cache_;
  }
  /// As after the app was started again.
  void reopen() { cache_ = nullptr; }

  std::size_t files() {
    return static_cast<std::size_t>(std::distance(fs::directory_iterator(folder / "made"), {}));
  }

  fs::path folder;

 private:
  std::unique_ptr<editor::MadeCache> cache_;
};

TEST_F(MadeFilesTest, MakesWholePicturesOfInterlacedOnes) {
  const fs::path original = kMedia / "interlaced.mp4";
  const auto made = make({original, "deinterlace", MadeKind::picture, {0, 800}});
  EXPECT_EQ(made.starts_at_ms, 0);
  const auto expected = gray_pictures(kMedia / "progressive.mp4");
  const auto before = gray_pictures(original);
  const auto after = gray_pictures(made.path);
  ASSERT_EQ(before.size(), expected.size());
  ASSERT_EQ(after.size(), expected.size());
  double error_before = 0;
  double error_after = 0;
  for (std::size_t i = 0; i < expected.size(); ++i) {
    EXPECT_NEAR(static_cast<double>(after[i].us), static_cast<double>(before[i].us), 100);
    error_before += difference(before[i], expected[i]);
    error_after += difference(after[i], expected[i]);
  }
  EXPECT_LT(error_after, 0.8 * error_before);
}

TEST_F(MadeFilesTest, KnowsTheTimeOfItsFirstPicture) {
  // At 59.94 pictures a second none is at 10 s; picture 600 is at 10 010. Each has its own shade.
  const fs::path original = video("long.mp4", 192, 108, {60'000, 1001}, 720,
                                  [](int i, int, int) { return 40 + i % 16 * 12; });
  const editor::MadeRequest request{original, "deinterlace", MadeKind::picture, {10'000, 12'000}};
  EXPECT_EQ(make(request).starts_at_ms, 10'010);
  reopen();
  EXPECT_FALSE(cache().find(request));  // it hasn't looked at the original yet
  cache().learn(original);
  const auto found = cache().find(request);
  ASSERT_TRUE(found);
  EXPECT_EQ(found->starts_at_ms, 10'010);
  const auto pictures = gray_pictures(found->path);
  ASSERT_GE(pictures.size(), 115U);
  const auto all = gray_pictures(original);
  for (const std::size_t i : {0U, 1U, 60U, 110U}) {
    EXPECT_NEAR(pictures[i].at(90, 50), all[600 + i].at(90, 50), 3) << i;
    EXPECT_NEAR(static_cast<double>(pictures[i].us), static_cast<double>(i) * 1001e6 / 60'000, 100);
  }
}

TEST_F(MadeFilesTest, IsNamedByContent) {
  const fs::path original = folder / "a.mp4";
  fs::copy(kMedia / "interlaced.mp4", original);
  editor::MadeRequest request{original, "deinterlace", MadeKind::picture, {0, 800}};
  EXPECT_FALSE(cache().name(request));
  cache().learn(original);
  const auto name = cache().name(request);
  ASSERT_TRUE(name);

  auto other = request;
  other.recipe = "noise=30";
  EXPECT_NE(cache().name(other), name);
  other = request;
  other.range.end_ms = 700;
  EXPECT_NE(cache().name(other), name);

  const auto changed = fs::last_write_time(original);
  const fs::path moved = folder / "b.mp4";
  fs::rename(original, moved);
  request.original = moved;
  cache().learn(moved);
  EXPECT_EQ(cache().name(request), name);

  // One byte at its end, with the same time of change.
  std::fstream file(moved, std::ios::in | std::ios::out | std::ios::binary);
  file.seekp(-1, std::ios::end);
  file.put('x');
  file.close();
  fs::last_write_time(moved, changed);
  reopen();
  cache().learn(moved);
  EXPECT_NE(cache().name(request), name);
}

TEST_F(MadeFilesTest, LeavesNothingWhenStopped) {
  const editor::MadeRequest request{
      kMedia / "interlaced.mp4", "deinterlace", MadeKind::picture, {0, 800}};
  EXPECT_FALSE(cache().make(request, [](double done) { return done < 0.5; }));
  EXPECT_EQ(files(), 0U);
  EXPECT_FALSE(cache().find(request));
  EXPECT_THROW(
      cache().make({kMedia / "sound.m4a", "deinterlace", MadeKind::picture, {0, 800}}, go_on),
      editor::MediaError);
  EXPECT_EQ(files(), 0U);
}

TEST_F(MadeFilesTest, TrimsTheLongestUnused) {
  std::vector<editor::MadeRequest> requests;
  std::vector<editor::MadeFile> made;
  for (const Ms end : {400, 600, 800}) {
    requests.push_back({kMedia / "interlaced.mp4", "deinterlace", MadeKind::picture, {0, end}});
    made.push_back(make(requests.back()));
  }
  const auto now = fs::file_time_type::clock::now();
  for (int i = 0; i < 3; ++i) {
    fs::last_write_time(made[static_cast<std::size_t>(i)].path, now - std::chrono::hours(9 - i));
  }
  // The first is the oldest, but in use.
  cache().trim(fs::file_size(made[0].path) + fs::file_size(made[2].path), {made[0].path});
  EXPECT_TRUE(fs::exists(made[0].path));
  EXPECT_FALSE(fs::exists(made[1].path));
  EXPECT_TRUE(fs::exists(made[2].path));
  EXPECT_FALSE(cache().find(requests[1]));
  cache().trim(0, {made[0].path});
  EXPECT_EQ(files(), 1U);
}

TEST_F(MadeFilesTest, KeepsTheVoiceAtItsPlace) {
  const fs::path original = kMedia / "spoken.m4a";
  const editor::MadeRequest request{original, "voice=100", MadeKind::sound, {0, 2400}};
  try {
    make(request);
  } catch (const editor::MediaError& error) {
    GTEST_SKIP() << error.what();
  }
  const auto made = cache().find(request);
  ASSERT_TRUE(made);
  const editor::MediaFacts facts = editor::probe(made->path);
  EXPECT_EQ(facts.duration_ms, 2400);
  const auto read = [](const fs::path& path) {
    std::vector<float> samples(2400 * 48 * 2);
    editor::SoundReader(path).read(0, samples.data(), 2400 * 48);
    return samples;
  };
  const auto before = read(original);
  const auto after = read(made->path);
  // Where they fit best, within 20 ms.
  double best = -1;
  int best_shift = -9999;
  for (int shift = -960; shift <= 960; shift += 4) {
    double sum = 0;
    for (int i = 960; i < 2400 * 48 - 960; i += 3) {
      sum +=
          before[static_cast<std::size_t>(i) * 2] * after[static_cast<std::size_t>(i + shift) * 2];
    }
    if (sum > best) {
      best = sum;
      best_shift = shift;
    }
  }
  EXPECT_LE(std::abs(best_shift), 96);  // 2 ms
  double energy_before = 0;
  double energy_after = 0;
  for (std::size_t i = 0; i < before.size(); i += 2) {
    energy_before += before[i] * before[i];
    energy_after += after[i] * after[i];
    ASSERT_NEAR(after[i], after[i + 1], 1e-6);
  }
  EXPECT_GT(energy_after, 0.5 * energy_before);  // the voice is still there
}

// --- stabilising ---

/// Blocks of 20 x 20 pixels, brightness 60 to 140, without repeats. With corners, as real footage.
double texture(double x, double y) {
  const auto column = static_cast<unsigned>(static_cast<int>(std::floor(x / 20)) + 1000);
  const auto row = static_cast<unsigned>(static_cast<int>(std::floor(y / 20)) + 1000);
  const unsigned mixed = (column * 73'856'093U ^ row * 19'349'663U) * 2'654'435'761U;
  return 60 + static_cast<double>(mixed >> 16) / 65'536 * 80;
}

/// The middle of the white spot nearest to a place.
std::pair<double, double> spot_near(const GrayPicture& picture, double x, double y) {
  double sum = 0;
  double sum_x = 0;
  double sum_y = 0;
  for (int row = std::max(0, static_cast<int>(y) - 60); row < static_cast<int>(y) + 60; ++row) {
    for (int column = static_cast<int>(x) - 60; column < static_cast<int>(x) + 60; ++column) {
      const double weight = std::max(0.0, picture.at(column, row) - 200);
      sum += weight;
      sum_x += weight * column;
      sum_y += weight * row;
    }
  }
  return {sum_x / sum, sum_y / sum};
}

double spread(const std::vector<double>& values) {
  const double mean =
      std::accumulate(values.begin(), values.end(), 0.0) / static_cast<double>(values.size());
  double sum = 0;
  for (const double value : values) sum += (value - mean) * (value - mean);
  return std::sqrt(sum / static_cast<double>(values.size()));
}

TEST_F(MadeFilesTest, CalmsAShakyPicture) {
  constexpr int kWide = 480;
  constexpr int kHigh = 270;
  const auto wave = [](int i, double hertz, double size) {
    return size * std::sin(2 * std::numbers::pi * hertz * i / 30);
  };
  // Shifts and turns by known amounts, with two white spots on the scene.
  const fs::path original =
      video("shaky.mp4", kWide, kHigh, {30, 1}, 210, [&](int i, int x, int y) {
        const double angle = wave(i, 2.7, 0.015);
        const double dx = x - kWide / 2.0 - wave(i, 2, 7);
        const double dy = y - kHigh / 2.0 - wave(i, 3.1, 5);
        const double sx = std::cos(angle) * dx + std::sin(angle) * dy;
        const double sy = std::cos(angle) * dy - std::sin(angle) * dx;
        if (std::hypot(sx - 150, sy) < 12 || std::hypot(sx + 150, sy) < 12) return 235.0;
        return texture(sx, sy);
      });
  const auto made = make({original, "stabilise=50", MadeKind::picture, {0, 7000}});
  const auto measure = [](const fs::path& path, double zoom) {
    std::vector<double> x;
    std::vector<double> y;
    std::vector<double> turn;
    const auto pictures = gray_pictures(path);
    EXPECT_EQ(pictures.size(), 210U);
    // At the ends of a file the camera is where it was, so there is less to see there.
    for (std::size_t i = 60; i < 150; ++i) {
      const GrayPicture& picture = pictures.at(i);
      const auto left = spot_near(picture, 240 - 150 * zoom, 135);
      const auto right = spot_near(picture, 240 + 150 * zoom, 135);
      x.push_back((left.first + right.first) / 2);
      y.push_back((left.second + right.second) / 2);
      turn.push_back(std::atan2(right.second - left.second, right.first - left.first));
    }
    return std::array{spread(x), spread(y), spread(turn)};
  };
  const auto before = measure(original, 1);
  const auto after = measure(made.path, 1.125);
  EXPECT_NEAR(before[0], 7 / std::numbers::sqrt2, 0.5);
  for (std::size_t i = 0; i < 3; ++i) EXPECT_LT(after[i], 0.25 * before[i]) << i;
}

TEST_F(MadeFilesTest, KeepsTheColoursOfHlg) {
  // Four large fields of plain colour, 10 bits, as an iPhone writes them.
  constexpr int kWide = 640;
  constexpr int kHigh = 360;
  const int colours[4][3] = {{300, 400, 700}, {500, 600, 420}, {650, 512, 512}, {200, 560, 540}};
  const fs::path original = folder / "hlg.mp4";
  const editor::PictureFormat format{.width = kWide,
                                     .height = kHigh,
                                     .rate = 30,
                                     .matrix = AVCOL_SPC_BT2020_NCL,
                                     .primaries = AVCOL_PRI_BT2020,
                                     .transfer = AVCOL_TRC_ARIB_STD_B67,
                                     .deep = true};
  {
    const auto picture =
        editor::make_buffer(kWide, kHigh, kCVPixelFormatType_420YpCbCr10BiPlanarVideoRange);
    CVPixelBufferLockBaseAddress(picture.get(), 0);
    for (std::size_t plane = 0; plane < 2; ++plane) {
      auto* data =
          static_cast<std::uint16_t*>(CVPixelBufferGetBaseAddressOfPlane(picture.get(), plane));
      const std::size_t stride = CVPixelBufferGetBytesPerRowOfPlane(picture.get(), plane) / 2;
      const int rows = plane == 0 ? kHigh : kHigh / 2;
      for (int y = 0; y < rows; ++y) {
        for (int x = 0; x < kWide; ++x) {
          const int* colour = colours[(y < rows / 2 ? 0 : 2) + (x < kWide / 2 ? 0 : 1)];
          data[static_cast<std::size_t>(y) * stride + static_cast<std::size_t>(x)] =
              static_cast<std::uint16_t>((plane == 0 ? colour[0] : colour[1 + x % 2]) << 6);
        }
      }
    }
    CVPixelBufferUnlockBaseAddress(picture.get(), 0);
    editor::tag_colours(picture, format);
    editor::PictureWriter writer(original, format);
    for (int i = 0; i < 30; ++i) writer.add(picture, i * 1'000'000 / 30);
    writer.finish();
  }
  const auto check = [&](const std::string& recipe) {
    const auto made = make({original, recipe, MadeKind::picture, {0, 1000}});
    int count = 0;
    editor::run_filters(
        made.path, editor::MediaKind::video, "format=yuv420p10le",
        [&](const AVFrame& frame, std::int64_t) {
          EXPECT_EQ(frame.color_trc, AVCOL_TRC_ARIB_STD_B67);
          EXPECT_EQ(frame.colorspace, AVCOL_SPC_BT2020_NCL);
          EXPECT_EQ(frame.color_range, AVCOL_RANGE_MPEG);
          ++count;
          for (int field = 0; field < 4; ++field) {
            for (int plane = 0; plane < 3; ++plane) {
              const int size = plane == 0 ? 1 : 2;
              const int x = (field % 2 ? 480 : 160) / size;
              const int y = (field / 2 ? 270 : 90) / size;
              const auto* row = reinterpret_cast<const std::uint16_t*>(
                  frame.data[plane] + static_cast<std::ptrdiff_t>(y) * frame.linesize[plane]);
              EXPECT_NEAR(row[x], colours[field][plane], 2) << field << " " << plane;
            }
          }
          return true;
        });
    EXPECT_EQ(count, 30) << recipe;
  };
  check("noise=30");
  check("stabilise=50");
}

// --- noise and slow motion ---

TEST_F(MadeFilesTest, TakesNoiseOutOfThePicture) {
  const fs::path original = video("noise.mp4", 320, 180, {30, 1}, 30, [](int i, int x, int y) {
    const unsigned mixed =
        (static_cast<unsigned>(i * 7919 + x * 104'729 + y * 1'299'709)) * 2654435761U;
    return 60 + static_cast<double>(mixed >> 16) / 65'536 * 12;  // ±6
  });
  const auto made = make({original, "noise=60", MadeKind::picture, {0, 1000}});
  const auto before = gray_pictures(original);
  const auto after = gray_pictures(made.path);
  ASSERT_EQ(before.size(), after.size());
  EXPECT_LT(difference(after[14], after[15]), 0.5 * difference(before[14], before[15]));
}

/// Whether this Mac is a virtual machine, like the one GitHub runs the tests on.
bool is_virtual_mac() {
  int is_virtual = 0;
  std::size_t size = sizeof(is_virtual);
  return sysctlbyname("kern.hv_vmm_present", &is_virtual, &size, nullptr, 0) == 0 &&
         is_virtual != 0;
}

TEST_F(MadeFilesTest, MakesPicturesInBetween) {
  if (!editor::can_smooth_motion()) GTEST_SKIP() << "needs macOS 15.4";
  // There macOS says that it can, and then fails: the scaler of the processor is missing.
  if (is_virtual_mac()) GTEST_SKIP() << "a virtual Mac can't make pictures in between";
  // A light square moves by 8 pixels a picture, and jumps back at a cut to another scene.
  const fs::path original = video("slow.mp4", 640, 360, {30, 1}, 20, [](int i, int x, int y) {
    const bool second = i >= 10;
    const int left = 100 + (i % 10) * 8;
    const bool inside = x >= left && x < left + 80 && y >= 140 && y < 220;
    return inside ? 220.0 : second ? 255 - texture(x, y) : texture(x, y) - 30;
  });
  const auto made = make({original, "smooth=2", MadeKind::picture, {0, 667}});
  const auto pictures = gray_pictures(made.path);
  const auto originals = gray_pictures(original);
  ASSERT_EQ(originals.size(), 20U);
  ASSERT_EQ(pictures.size(), 39U);
  const auto left_edge = [](const GrayPicture& picture) {
    int x = 60;
    while (x < 400 && picture.at(x, 180) < 190) ++x;
    return x;
  };
  for (std::size_t i = 0; i < pictures.size(); ++i) {
    EXPECT_NEAR(static_cast<double>(pictures[i].us), static_cast<double>(i) * 1e6 / 60, 100) << i;
    if (i % 2 == 0) {
      EXPECT_LT(difference(pictures[i], originals[i / 2]), 3) << i;
    } else if (i < 19) {
      EXPECT_NEAR(left_edge(pictures[i]), 100 + static_cast<double>(i) * 4, 3) << i;
    }
  }
  // Nothing is made across the cut.
  EXPECT_LT(difference(pictures[19], originals[9]), 3);
}

// --- outlines of persons (plan 31) ---

/// Needs a made file by its name only.
class Outlines : public MadeFilesTest {
 protected:
  void SetUp() override {
    MadeFilesTest::SetUp();
    original = folder / "a.mp4";
    fs::copy(kMedia / "interlaced.mp4", original);
    cache().learn(original);
  }
  std::vector<editor::NeededFile> needed(int strength) {
    const json processing = strength > 0 ? json{{"stabilise_percent", strength}} : json::object();
    return needed_files(document_with(processing, {{"mask", kPerson}}), {asset_of(30, 1)},
                        {{"a", original}}, true);
  }
  void put(const editor::MadeRequest& request, const std::string& ending) {
    std::ofstream(folder / "made" / (*cache().name(request) + ending)) << "x";
    reopen();
    cache().learn(original);
  }
  fs::path original;
};

TEST_F(Outlines, AreOnlyUsedWithTheirPicture) {
  const auto at_50 = needed(50);
  ASSERT_EQ(at_50.size(), 2U);
  EXPECT_EQ(at_50[1].request.recipe, "stabilise=50;person=1");
  put(at_50[1].request, ".0.mp4");
  EXPECT_FALSE(find_made(cache(), at_50)["c1"].person);  // its picture is missing
  put(at_50[0].request, ".0.mp4");
  auto made = find_made(cache(), at_50)["c1"];
  EXPECT_TRUE(made.picture && made.person);
  // Another strength has neither. Back at the first one, both are found.
  made = find_made(cache(), needed(80))["c1"];
  EXPECT_FALSE(made.picture || made.person);
  made = find_made(cache(), at_50)["c1"];
  EXPECT_TRUE(made.picture && made.person);
}

TEST_F(Outlines, OfTheOriginalNeedNoPicture) {
  auto files = needed(50);
  put(files[0].request, ".0.mp4");
  find_in_originals(files, {"c2"});
  EXPECT_EQ(files[1].request.recipe, "stabilise=50;person=1");
  find_in_originals(files, {"c1"});
  EXPECT_EQ(files[1].request.recipe, "person=1");
  EXPECT_FALSE(editor::picture_of(files[1].request));
  put(files[1].request, ".0.nobody.mp4");
  const auto made = find_made(cache(), files)["c1"];
  // The made picture would not fit this outline.
  EXPECT_FALSE(made.picture);
  ASSERT_TRUE(made.person);
  EXPECT_TRUE(made.person->nobody);
  EXPECT_EQ(made.person->starts_at_ms, 0);
}

TEST_F(Outlines, KeepTheirNameWhenThePictureIsMadeAgain) {
  const editor::MadeRequest picture{original, "deinterlace", MadeKind::picture, {0, 800}};
  const editor::MadeRequest outline{original, "deinterlace;person=1", MadeKind::person, {0, 800}};
  EXPECT_THROW(cache().make(outline, go_on), editor::MediaError);  // the picture comes first
  const auto name = cache().name(outline);
  const fs::path made = make(picture).path;
  fs::remove(made);
  make(picture);
  EXPECT_EQ(cache().name(outline), name);
  EXPECT_NE(cache().name(picture), name);
}

/// Finds a white left part, which grows by 8 columns with each picture of the shot.
class CountingFinder : public editor::PersonFinder {
 public:
  explicit CountingFinder(bool sees) : sees_(sees) {}
  editor::PixelBuffer find(const editor::PixelBuffer& picture) override {
    EXPECT_EQ(CVPixelBufferGetWidth(picture.get()), 320U);
    if (!sees_) return nullptr;
    ++count_;
    auto outline = editor::make_buffer(128, 96, kCVPixelFormatType_OneComponent8);
    CVPixelBufferLockBaseAddress(outline.get(), 0);
    auto* bytes = static_cast<std::uint8_t*>(CVPixelBufferGetBaseAddress(outline.get()));
    const std::size_t stride = CVPixelBufferGetBytesPerRow(outline.get());
    for (std::size_t y = 0; y < 96; ++y) {
      for (std::size_t x = 0; x < 128; ++x) bytes[y * stride + x] = x < count_ * 8 ? 255 : 0;
    }
    CVPixelBufferUnlockBaseAddress(outline.get(), 0);
    return outline;
  }

 private:
  bool sees_;
  std::size_t count_ = 0;
};

TEST_F(MadeFilesTest, LooksAtEveryShotAnew) {
  const fs::path original = video("cut.mp4", 320, 180, {30, 1}, 20, [](int i, int x, int y) {
    return i < 10 ? texture(x, y) - 30 : 255 - texture(x, y);
  });
  const fs::path output = folder / "outline.mp4";
  int finders = 0;
  const auto made = editor::make_person(original, std::nullopt, output, go_on, [&] {
    ++finders;
    return std::make_unique<CountingFinder>(true);
  });
  ASSERT_TRUE(made);
  EXPECT_EQ(finders, 2);
  EXPECT_FALSE(made->nobody);
  const auto pictures = gray_pictures(output);
  ASSERT_EQ(pictures.size(), 20U);
  EXPECT_EQ(pictures[0].width, 128);
  for (std::size_t i = 0; i < 20; ++i) {
    EXPECT_NEAR(static_cast<double>(pictures[i].us), static_cast<double>(i) * 1e6 / 30, 100);
    // The second shot begins with picture 10, and there with 8 columns again.
    const int white = (static_cast<int>(i) % 10 + 1) * 8;
    EXPECT_GT(pictures[i].at(white - 4, 50), 225) << i;
    EXPECT_LT(pictures[i].at(white + 3, 50), 30) << i;
  }
}

TEST_F(MadeFilesTest, FindsNobodyOrFails) {
  const fs::path original =
      video("plain.mp4", 320, 180, {30, 1}, 20, [](int, int, int) { return 100; });
  // One picture in ten that can't be looked at gets the outline before it.
  class Blinking : public CountingFinder {
   public:
    explicit Blinking(int every) : CountingFinder(true), every_(every) {}
    editor::PixelBuffer find(const editor::PixelBuffer& picture) override {
      return ++seen_ % every_ == 0 ? nullptr : CountingFinder::find(picture);
    }

   private:
    int every_;
    int seen_ = 0;
  };
  const fs::path output = folder / "outline.mp4";
  const auto with = [&](int every) {
    return editor::make_person(original, std::nullopt, output, go_on,
                               [&] { return std::make_unique<Blinking>(every); });
  };
  ASSERT_TRUE(with(10));
  const auto pictures = gray_pictures(output);
  ASSERT_EQ(pictures.size(), 20U);
  EXPECT_LT(difference(pictures[9], pictures[8]), 1);
  EXPECT_GT(difference(pictures[10], pictures[9]), 5);
  EXPECT_THROW(with(3), editor::MediaError);
  EXPECT_THROW(editor::make_person(original, std::nullopt, output, go_on,
                                   [] { return std::make_unique<CountingFinder>(false); }),
               editor::MediaError);
  EXPECT_FALSE(editor::make_person(
      original, std::nullopt, output, [](double done) { return done < 0.5; },
      [] { return std::make_unique<CountingFinder>(true); }));
}

/// With Vision itself.
TEST_F(MadeFilesTest, RemembersThatNobodyIsThere) {
  // As in KnowsTheTimeOfItsFirstPicture, the made picture begins at 10 010.
  const fs::path original = video("long.mp4", 192, 108, {60'000, 1001}, 660,
                                  [](int i, int, int) { return 40 + i % 16 * 12; });
  const editor::MadeRequest picture{original, "deinterlace", MadeKind::picture, {10'000, 11'000}};
  const editor::MadeRequest outline{
      original, "deinterlace;person=1", MadeKind::person, {10'000, 11'000}};
  const auto made = make(picture);
  try {
    cache().make(outline, go_on);
  } catch (const editor::MediaError& error) {
    GTEST_SKIP() << error.what();
  }
  reopen();
  cache().learn(original);
  const auto found = cache().find(outline);
  ASSERT_TRUE(found);
  EXPECT_TRUE(found->nobody);
  EXPECT_EQ(found->starts_at_ms, 10'010);
  const auto times = [](const fs::path& path) {
    std::vector<std::int64_t> result;
    for (const GrayPicture& one : gray_pictures(path)) result.push_back(one.us);
    return result;
  };
  const auto expected = times(made.path);
  const auto got = times(found->path);
  ASSERT_EQ(got.size(), expected.size());
  for (std::size_t i = 0; i < got.size(); ++i) {
    EXPECT_NEAR(static_cast<double>(got[i]), static_cast<double>(expected[i]), 100) << i;
  }
}

}  // namespace
