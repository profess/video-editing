// The engine without a window: which frame belongs to a time, the picture store, the ring buffer,
// the colour matrices, and decoding the small fixture files.
#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <numeric>
#include <thread>
#include <vector>

#include "engine/drawing/colour.hpp"
#include "engine/sound/ring_buffer.hpp"
#include "engine/video/frame_times.hpp"
#include "engine/video/picture_store.hpp"
#include "engine/video/video_decoder.hpp"
#include "engine/video/video_source.hpp"
#include "media/media_file.hpp"

namespace {

namespace fs = std::filesystem;
using editor::PictureStore;
using editor::Rate;

const fs::path kMedia = fs::path(FIXTURES_DIR) / "media";

// --- frame numbers and times ---

TEST(FrameTimes, RoundsToTheNearestFrameAndHalvesUp) {
  constexpr Rate thirty{30, 1};
  EXPECT_EQ(editor::frame_at(0, thirty), 0);
  EXPECT_EQ(editor::frame_at(16'666, thirty), 0);
  EXPECT_EQ(editor::frame_at(16'667, thirty), 1);
  EXPECT_EQ(editor::frame_at(500'000, Rate{1, 1}), 1);
  EXPECT_EQ(editor::frame_at(-5, thirty), 0);
  EXPECT_EQ(editor::frame_time_us(1, thirty), 33'333);
  EXPECT_EQ(editor::frame_time_us(2, thirty), 66'667);
  EXPECT_EQ(editor::nominal_time_us(40'000, thirty), 33'333);
}

TEST(FrameTimes, KeepsCountInLongFilesWithOddRates) {
  constexpr Rate ntsc{60'000, 1001};
  const std::int64_t frame = 12LL * 3600 * 60;  // about 12 hours
  EXPECT_EQ(editor::frame_at(editor::frame_time_us(frame, ntsc), ntsc), frame);
}

// --- which picture to show ---

PictureStore filled(std::size_t max, const std::vector<std::int64_t>& run) {
  PictureStore store(max);
  std::optional<std::int64_t> previous;
  for (const std::int64_t us : run) {
    store.add({.us = us}, previous);
    previous = us;
  }
  return store;
}

TEST(PictureStore, IsEmptyAtFirst) {
  const PictureStore store(4);
  EXPECT_EQ(store.closest(0).picture, nullptr);
  EXPECT_EQ(store.first_gap(5, 10), 5);
}

TEST(PictureStore, TakesTheCloserNeighbourAndTheEarlierOfTwo) {
  const PictureStore store = filled(9, {0, 100, 200});
  EXPECT_EQ(store.closest(140).picture->us, 100);
  EXPECT_EQ(store.closest(150).picture->us, 100);
  EXPECT_EQ(store.closest(151).picture->us, 200);
  EXPECT_TRUE(store.closest(151).exact);
}

TEST(PictureStore, IsNotSureBeyondWhatItKnows) {
  PictureStore store = filled(9, {100, 200});
  EXPECT_TRUE(store.closest(200).exact);
  EXPECT_FALSE(store.closest(210).exact);
  EXPECT_FALSE(store.closest(90).exact);
  store.mark_first(100);
  store.mark_last(200);
  EXPECT_TRUE(store.closest(210).exact);
  EXPECT_TRUE(store.closest(90).exact);
}

TEST(PictureStore, IsNotSureBetweenTwoSeparateRuns) {
  PictureStore store = filled(9, {0, 100});
  store.add({.us = 500}, std::nullopt);
  EXPECT_FALSE(store.closest(400).exact);
  EXPECT_EQ(store.closest(400).picture->us, 500);
  EXPECT_EQ(store.first_gap(0, 600), 101);
}

TEST(PictureStore, DropsTheFarthestButRemembersWhatFollowed) {
  PictureStore store = filled(3, {0, 100, 200, 300, 400});
  store.trim(0);
  EXPECT_EQ(store.size(), 3);
  EXPECT_TRUE(store.closest(240).exact);   // 200 is closer than the dropped 300
  EXPECT_FALSE(store.closest(260).exact);  // the dropped 300 is closer
  EXPECT_EQ(store.first_gap(0, 1000), 300);
  store.trim(0);
  EXPECT_EQ(store.size(), 3);
}

TEST(PictureStore, KeepsWhatComesNextWhilePlaying) {
  PictureStore store = filled(3, {0, 100, 200, 300, 400});
  store.trim(210, true);
  EXPECT_EQ(store.size(), 3);
  EXPECT_FALSE(store.first_gap(210, 400).has_value());  // 200, which is shown now, 300 and 400
}

// --- sound samples between threads ---

TEST(PictureStore, KeepsAStepBackWhilePlayingBackwards) {
  PictureStore store = filled(4, {0, 100, 200, 300, 400, 500, 600});
  // Those before the range go first, then those after it.
  EXPECT_TRUE(store.trim_to_range(200, 400));
  EXPECT_EQ(store.size(), 4);
  EXPECT_FALSE(store.closest(0).exact);
  EXPECT_TRUE(store.closest(200).exact);
  EXPECT_TRUE(store.closest(400).exact);
  EXPECT_TRUE(store.closest(500).exact);
  store.set_max(2);
  EXPECT_FALSE(store.trim_to_range(200, 400)) << "three pictures don't fit";
  EXPECT_EQ(store.size(), 2);
}

TEST(PictureStore, LaterPicturesDoNotMakeItFull) {
  // As after a loop's jump back: what is there belongs to the end of the round.
  const PictureStore store = filled(5, {1000, 1100, 1200, 1300, 1400});
  EXPECT_TRUE(store.is_full_between(1000, 1400));
  EXPECT_FALSE(store.is_full_between(0, 400));
}

TEST(RingBuffer, KeepsOrderBetweenThreads) {
  editor::RingBuffer ring(1000);
  constexpr int kCount = 200'000;
  std::thread writer([&] {
    std::vector<float> block(37);
    for (int next = 0; next < kCount;) {
      std::iota(block.begin(), block.end(), static_cast<float>(next));
      const auto wanted = std::min<std::size_t>(block.size(), kCount - next);
      next += static_cast<int>(ring.write(block.data(), wanted));
    }
  });
  int expected = 0;
  std::vector<float> block(64);
  while (expected < kCount) {
    const std::size_t got = ring.read(block.data(), block.size());
    for (std::size_t i = 0; i < got; ++i) ASSERT_EQ(block[i], static_cast<float>(expected++));
  }
  writer.join();
  EXPECT_EQ(ring.size(), 0);
}

TEST(RingBuffer, TakesOnlyWhatFits) {
  editor::RingBuffer ring(4);
  const std::vector<float> samples{1, 2, 3, 4, 5, 6};
  EXPECT_EQ(ring.write(samples.data(), 6), 4);
  std::vector<float> out(6);
  EXPECT_EQ(ring.read(out.data(), 6), 4);
}

// --- colours ---

std::vector<double> rgb(const editor::Colour& colour, int bits, double y, double u, double v) {
  const auto m = editor::yuv_to_rgb(colour, bits);
  const double scale = bits > 8 ? 64.0 / 65535 : 1.0 / 255;
  std::vector<double> out;
  out.reserve(3);
  for (std::size_t row = 0; row < 3; ++row) {
    out.push_back((m[row] * y + m[4 + row] * u + m[8 + row] * v) * scale + m[12 + row]);
  }
  return out;
}

void expect_colour(const std::vector<double>& actual, const std::vector<double>& expected) {
  for (std::size_t i = 0; i < 3; ++i) EXPECT_NEAR(actual[i], expected[i], 0.005) << "part " << i;
}

TEST(Colour, KnowsBlackWhiteAndRed) {
  using Matrix = editor::Colour::Matrix;
  expect_colour(rgb({}, 8, 16, 128, 128), {0, 0, 0});
  expect_colour(rgb({}, 8, 235, 128, 128), {1, 1, 1});
  // Pure red as each standard stores it.
  expect_colour(rgb({.matrix = Matrix::bt709}, 8, 63, 102, 240), {1, 0, 0});
  expect_colour(rgb({.matrix = Matrix::bt601}, 8, 81.5, 90, 240), {1, 0, 0});
  expect_colour(rgb({.matrix = Matrix::bt2020}, 10, 294, 387, 960), {1, 0, 0});
  expect_colour(rgb({.full_range = true}, 8, 255, 128, 128), {1, 1, 1});
  expect_colour(rgb({.full_range = true}, 10, 1023, 512, 512), {1, 1, 1});
}

// --- decoding ---

/// The fixture files, and with PLAYBACK_CLIPS the videos in that folder (see
/// scripts/make_playback_clips.sh).
std::vector<fs::path> videos() {
  std::vector<fs::path> files{kMedia / "footage.mkv", kMedia / "rotated.mp4"};
  if (const char* folder = std::getenv("PLAYBACK_CLIPS")) {
    for (const auto& entry : fs::directory_iterator(folder)) {
      if (entry.path().extension() == ".mp4") files.push_back(entry.path());
    }
  }
  return files;
}

class DecodeFile : public testing::TestWithParam<fs::path> {};

TEST_P(DecodeFile, GivesEveryPictureOnceAndInOrder) {
  const fs::path& file = GetParam();
  editor::VideoDecoder decoder(file);
  std::vector<std::int64_t> times;
  while (const auto picture = decoder.next()) {
    EXPECT_NE(picture->pixels, nullptr);
    times.push_back(picture->us);
  }
  EXPECT_EQ(times, editor::VideoDecoder::all_times(file));
}

TEST_P(DecodeFile, SeeksToAKeyFrameBeforeTheTime) {
  const fs::path& file = GetParam();
  editor::VideoDecoder decoder(file);
  const auto times = editor::VideoDecoder::all_times(file);
  for (std::size_t i = 0; i < times.size(); i += 1 + times.size() / 100) {
    const std::int64_t time = times[i];
    decoder.seek(time);
    const auto picture = decoder.next();
    ASSERT_TRUE(picture);
    EXPECT_LE(picture->us, time);
  }
}

TEST_P(DecodeFile, FindsTheClosestPictureWhereverItJumps) {
  const fs::path& file = GetParam();
  const auto times = editor::VideoDecoder::all_times(file);
  editor::VideoSource source(file, 64, [] {});
  const std::int64_t end = times.back() + 500'000;
  for (std::int64_t i = 0; i < 40; ++i) {
    const std::int64_t us = i * 7'919'993 % end;
    source.want(us, 0);
    editor::VideoSource::Shown shown;
    for (int tries = 0; tries < 5000 && !shown.exact; ++tries) {
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
      shown = source.picture_at(us);
    }
    ASSERT_TRUE(shown.exact) << us << " " << source.error();
    const auto distance = [&](std::int64_t time) { return std::abs(time - us); };
    EXPECT_EQ(shown.picture->us, std::ranges::min(times, {}, distance)) << us;
  }
}

TEST_P(DecodeFile, FindsEveryPictureBackwards) {
  const fs::path file = GetParam();
  auto times = editor::VideoDecoder::all_times(file);
  std::ranges::sort(times);
  editor::VideoSource source(file, 8, [] {});
  source.set_max_pictures(16);
  // All pictures of the last second and a half, from the end on.
  const std::size_t count = std::min<std::size_t>(times.size(), 45);
  for (std::size_t i = 1; i <= count; ++i) {
    const std::int64_t us = times[times.size() - i];
    source.want_before(us, (editor::step_backwards(16)) * 33'333);
    editor::VideoSource::Shown shown;
    for (int tries = 0; tries < 5000 && !shown.exact; ++tries) {
      shown = source.picture_at(us);
      if (!shown.exact) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    ASSERT_TRUE(shown.exact) << us;
    EXPECT_EQ(shown.picture->us, us);
  }
}

INSTANTIATE_TEST_SUITE_P(Media, DecodeFile, testing::ValuesIn(videos()), [](const auto& info) {
  return info.param.parent_path().stem().string() == "media" ? info.param.stem().string()
                                                             : "clip_" + info.param.stem().string();
});

TEST(VideoDecoder, RefusesAFileWithoutPictures) {
  EXPECT_THROW(editor::VideoDecoder(kMedia / "sound.m4a"), editor::MediaError);
  EXPECT_THROW(editor::VideoDecoder(kMedia / "missing.mp4"), editor::MediaError);
}

}  // namespace
