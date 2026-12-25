#include "app/playback_test/measure.hpp"

#include <QCoreApplication>
#include <QEventLoop>
#include <QQuickWindow>
#include <QTimer>
#include <algorithm>
#include <cmath>
#include <functional>
#include <iostream>
#include <optional>
#include <random>
#include <rfl/json.hpp>
#include <set>
#include <string>
#include <vector>

namespace editor {

struct SeekTimes {
  /// Milliseconds until a picture from the target's key-frame interval was on the screen.
  double near_median = 0;
  double near_worst = 0;
  /// Milliseconds until the exact picture was.
  double exact_median = 0;
  double exact_worst = 0;
  int timed_out = 0;
};

struct Report {
  std::string file;
  bool hardware = false;
  int width = 0;
  int height = 0;
  double fps = 0;
  int frames_due = 0;
  int frames_dropped = 0;
  double dropped_percent = 0;
  SeekTimes seeks;
  /// Seeks whose picture had another number than expected, or null without readable numbers.
  std::optional<int> wrong_frames;
  double scrub_pictures_per_second = 0;
  /// Milliseconds that flashes are drawn after their clicks are heard; null without them.
  std::optional<double> picture_after_sound_median;
  std::optional<double> picture_after_sound_worst;
};

namespace {

constexpr double kPlaySeconds = 20;
constexpr int kSeeks = 50;
constexpr double kSeekTimeout = 5;
constexpr double kScrubSeconds = 10;

/// Lets the window work until `done` or for `seconds`. Whether it got done.
bool wait(double seconds, const std::function<bool()>& done = [] { return false; }) {
  const double end = SoundOutput::now() + seconds;
  QEventLoop loop;
  QTimer timer;
  timer.setTimerType(Qt::PreciseTimer);
  QObject::connect(&timer, &QTimer::timeout, &loop, [&] {
    if (SoundOutput::now() >= end || done()) loop.quit();
  });
  timer.start(4);
  loop.exec();
  return done();
}

double median(std::vector<double> values) {
  if (values.empty()) return 0;
  std::ranges::sort(values);
  return values[values.size() / 2];
}

double worst(const std::vector<double>& values) {
  const auto by_size = [](double a, double b) { return std::abs(a) < std::abs(b); };
  return values.empty() ? 0 : *std::ranges::max_element(values, by_size);
}

/// The index of the time closest to `us`; the earlier one of two.
std::size_t closest(const std::vector<std::int64_t>& times, std::int64_t us) {
  const auto after = std::ranges::lower_bound(times, us);
  if (after == times.begin()) return 0;
  const auto before = std::prev(after);
  const bool take_after = after != times.end() && *after - us < us - *before;
  return static_cast<std::size_t>((take_after ? after : before) - times.begin());
}

void measure_playing(PlayerController& controller, DrawnLog& log,
                     const std::vector<std::int64_t>& times, Report& report) {
  Player& player = *controller.player();
  controller.seek(0);
  wait(1);
  player.sound().watch_clicks();
  log.clear();
  controller.toggle();
  wait(kPlaySeconds);
  const std::int64_t end = player.position_us();
  controller.toggle();
  const std::vector<double> clicks = player.sound().clicks();
  wait(0.3);
  const std::vector<Drawn> drawn = log.entries();

  // The first and last moments are left out: starting and stopping are not playing.
  std::set<std::int64_t> seen;
  for (const Drawn& entry : drawn) seen.insert(entry.us);
  for (const std::int64_t time : times) {
    if (time < 200'000 || time > end - 200'000) continue;
    ++report.frames_due;
    if (!seen.contains(time)) ++report.frames_dropped;
  }
  report.dropped_percent = 100.0 * report.frames_dropped / std::max(report.frames_due, 1);

  std::vector<double> offsets;
  bool flash = true;  // the first one was on the screen before playing began
  for (const Drawn& entry : drawn) {
    if (entry.flash && !flash) {
      const auto click = std::ranges::min_element(
          clicks, {}, [&](double heard) { return std::abs(heard - entry.at); });
      if (click != clicks.end()) offsets.push_back((entry.at - *click) * 1000);
    }
    flash = entry.flash;
  }
  if (!offsets.empty()) {
    report.picture_after_sound_median = median(offsets);
    report.picture_after_sound_worst = worst(offsets);
  }
}

void measure_seeks(PlayerController& controller, DrawnLog& log,
                   const std::vector<std::int64_t>& times, Report& report) {
  Player& player = *controller.player();
  const VideoDecoder keys(report.file);
  std::mt19937 random(1);  // always the same times
  std::vector<double> near;
  std::cerr << "seeking\n";
  std::vector<double> exact;
  int numbered = 0;
  int wrong = 0;
  for (int i = 0; i < kSeeks; ++i) {
    const auto target_ms = static_cast<std::int64_t>(
        random() % static_cast<std::uint32_t>(std::max<std::int64_t>(controller.duration_ms(), 1)));
    const std::int64_t nominal = nominal_time_us(target_ms * 1000, player.rate());
    const std::size_t number = closest(times, nominal);
    const std::int64_t expected = times[number];
    const std::int64_t key = keys.key_frame_before(expected).value_or(expected);
    // A picture that is already there would not be drawn again, so the seek is never to that one.
    log.clear();
    const double asked = SoundOutput::now();
    controller.seek(target_ms);
    double near_at = 0;
    double exact_at = 0;
    const bool done = wait(kSeekTimeout, [&] {
      for (const Drawn& entry : log.entries()) {
        if (entry.at == 0) continue;
        if (near_at == 0 && entry.us >= key && entry.us <= expected) near_at = entry.at;
        if (exact_at == 0 && entry.us == expected) exact_at = entry.at;
      }
      return exact_at != 0;
    });
    if (!done) {
      ++report.seeks.timed_out;
      continue;
    }
    near.push_back((near_at - asked) * 1000);
    exact.push_back((exact_at - asked) * 1000);
    wait(0.1);  // for the marks, and to see that the picture stays
    const Drawn last = log.entries().back();
    if (last.number >= 0) ++numbered;
    if (last.number >= 0 && last.number != static_cast<int>(number)) ++wrong;
  }
  report.seeks.near_median = median(near);
  report.seeks.near_worst = worst(near);
  report.seeks.exact_median = median(exact);
  report.seeks.exact_worst = worst(exact);
  if (numbered > 0) report.wrong_frames = wrong + report.seeks.timed_out;
}

void measure_scrubbing(PlayerController& controller, DrawnLog& log, Report& report) {
  const double span_ms =
      std::min<double>(static_cast<double>(controller.duration_ms()) - 100, 10'000);
  controller.seek(0);
  wait(1);
  log.clear();
  std::cerr << "scrubbing\n";
  const double start = SoundOutput::now();
  while (true) {
    const double at = (SoundOutput::now() - start) / kScrubSeconds;  // 0 to 1 there, 1 to 2 back
    if (at >= 2) break;
    controller.seek(static_cast<qint64>(span_ms * (at < 1 ? at : 2 - at)));
    wait(1.0 / 60);
  }
  int changes = 0;
  std::int64_t last = -1;
  for (const Drawn& entry : log.entries()) {
    if (entry.at != 0 && entry.us != last) ++changes;
    last = entry.us;
  }
  report.scrub_pictures_per_second = changes / (2 * kScrubSeconds);
}

}  // namespace

void measure(PlayerController* controller, const QString& file) {
  controller->open(QUrl::fromLocalFile(file));
  if (!controller->player()) {
    std::cerr << controller->error().toStdString() << "\n";
    QCoreApplication::exit(1);
    return;
  }
  const Player& player = *controller->player();
  Report report{.file = file.toStdString(),
                .hardware = player.video().in_hardware(),
                .width = player.facts().width,
                .height = player.facts().height,
                .fps = static_cast<double>(player.facts().fps_num) / player.facts().fps_den};
  const std::vector<std::int64_t> times = VideoDecoder::all_times(report.file);
  auto log = std::make_shared<DrawnLog>();
  controller->view()->set_log(log);
  QQuickWindow* window = controller->view()->window();
  window->setFlag(Qt::WindowStaysOnTopHint);
  window->show();
  window->raise();
  window->requestActivate();
  wait(1.5);
  if (log->entries().empty() || !window->isExposed()) {
    std::cerr << "nothing was drawn: the window must be visible while measuring\n";
    QCoreApplication::exit(1);
    return;
  }
  std::cerr << "playing\n";
  measure_playing(*controller, *log, times, report);
  measure_seeks(*controller, *log, times, report);
  measure_scrubbing(*controller, *log, report);
  std::cout << rfl::json::write(report, rfl::json::pretty) << "\n" << std::flush;
  QCoreApplication::exit(0);
}

}  // namespace editor
