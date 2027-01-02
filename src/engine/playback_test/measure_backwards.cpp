#include "engine/playback_test/measure_backwards.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <memory>
#include <rfl/json.hpp>
#include <thread>

#include "engine/video/frame_times.hpp"
#include "engine/video/source_pool.hpp"
#include "engine/video/video_source.hpp"
#include "media/media_file.hpp"

namespace editor {
namespace {

using Clock = std::chrono::steady_clock;

constexpr std::int64_t kPrepareFrames = 90;

struct Result {
  std::int64_t pictures = 0;
  std::int64_t late = 0;
  double late_percent = 0;
};

struct Report {
  std::string file;
  std::string rate;
  Result backwards;
  Result loop;
};

/// Calls `show` once for each picture when its time has come; it says whether the picture is there.
template <class Show>
Result play(std::int64_t pictures, Rate rate, Show show) {
  Result result{.pictures = pictures};
  const auto begin = Clock::now();
  for (std::int64_t i = 0; i < pictures; ++i) {
    std::this_thread::sleep_until(begin + std::chrono::microseconds(frame_time_us(i, rate)));
    if (!show(i)) ++result.late;
  }
  result.late_percent = 100.0 * static_cast<double>(result.late) / static_cast<double>(pictures);
  return result;
}

}  // namespace

std::string measure_backwards(const std::filesystem::path& file) {
  const MediaFacts facts = probe(file);
  const Rate rate{facts.fps_num, facts.fps_den};
  const std::int64_t all = frame_at(facts.duration_ms * 1000, rate);
  const std::size_t room = pictures_backwards(facts.width, facts.height);
  const auto source = [&] { return std::make_unique<VideoSource>(file, room, [] {}); };
  const auto is_there = [&](const VideoSource& from, std::int64_t frame) {
    return from.picture_at(frame_time_us(frame, rate)).exact;
  };
  Report report{.file = file.string(),
                .rate = std::to_string(rate.num) + "/" + std::to_string(rate.den)};

  {
    const auto video = source();
    const std::int64_t behind = frame_time_us(step_backwards(room), rate);
    const std::int64_t last = all - 2;
    video->want_before(frame_time_us(last, rate), behind);
    std::this_thread::sleep_for(std::chrono::milliseconds(1500));  // as the preview prepares it
    report.backwards = play(std::min(frame_at(10'000'000, rate), last), rate, [&](std::int64_t i) {
      video->want_before(frame_time_us(last - i, rate), behind);
      return is_there(*video, last - i);
    });
  }

  const std::array<std::unique_ptr<VideoSource>, 2> turns = {source(), source()};
  const std::int64_t first = frame_at(1'000'000, rate);
  const std::int64_t length = frame_at(2'000'000, rate);
  const auto ahead = std::int64_t{200'000};
  turns[0]->want(frame_time_us(first, rate), ahead);
  std::this_thread::sleep_for(std::chrono::milliseconds(1500));
  report.loop = play(5 * length, rate, [&](std::int64_t i) {
    const auto turn = static_cast<std::size_t>(i / length % 2);
    const std::int64_t frame = i % length;
    if (length - frame <= kPrepareFrames) turns[1 - turn]->want(frame_time_us(first, rate), ahead);
    turns[turn]->want(frame_time_us(first + frame, rate), ahead);
    return is_there(*turns[turn], first + frame);
  });
  return rfl::json::write(report, rfl::json::pretty);
}

}  // namespace editor
