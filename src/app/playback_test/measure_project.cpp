#include "app/playback_test/measure_project.hpp"

#include <QCoreApplication>
#include <QEventLoop>
#include <QFileInfo>
#include <QQuickItem>
#include <QTemporaryDir>
#include <QTimer>
#include <algorithm>
#include <cmath>
#include <functional>
#include <iostream>
#include <map>
#include <mutex>
#include <random>
#include <rfl/json.hpp>
#include <string>
#include <vector>

#include "agent/tools/caption_tools.hpp"
#include "app/background/indexer.hpp"
#include "app/background/maker.hpp"
#include "app/editor/timeline_controller.hpp"
#include "export/export_video.hpp"

namespace editor {

/// From a movement of the mouse to the window's next picture.
struct Smoothness {
  int pictures = 0;
  double median_ms = 0;
  double worst_ms = 0;
};

struct ProjectReport {
  std::string file;
  int clips = 0;
  bool while_indexing = false;
  int speed_percent = 100;
  std::string transition;
  bool effects = false;
  bool persons = false;
  int fps = 30;
  int captions = 0;
  /// From asking for the project until the window shows it.
  double open_ms = 0;
  int cuts_played = 0;
  int frames_due = 0;
  int frames_dropped = 0;
  double dropped_percent = 0;
  /// How long after a cut the first right picture of the new clip came.
  double after_cut_median_ms = 0;
  double after_cut_worst_ms = 0;
  int cuts_later_than_100_ms = 0;
  Smoothness scrolling;
  Smoothness dragging;
  /// Why the drag was refused, if it was: then nothing moved.
  std::string drag_refused;
};

struct ExportReport {
  std::string file;
  int clips = 0;
  double video_seconds = 0;
  double export_seconds = 0;
};

namespace {

constexpr double kMoveSeconds = 8;

struct NoKeys : KeyStore {
  bool has_key() const override { return false; }
  std::optional<std::string> key() const override { return std::nullopt; }
  bool set_key(const std::string& /*key*/) override { return false; }
};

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

/// When the window showed new pictures.
class WindowLog {
 public:
  explicit WindowLog(QQuickWindow* window) {
    connection_ = QObject::connect(
        window, &QQuickWindow::frameSwapped, window,
        [this] {
          const std::scoped_lock lock(mutex_);
          times_.push_back(SoundOutput::now());
        },
        Qt::DirectConnection);
  }
  ~WindowLog() { QObject::disconnect(connection_); }
  WindowLog(const WindowLog&) = delete;
  WindowLog& operator=(const WindowLog&) = delete;

  std::size_t count() const {
    const std::scoped_lock lock(mutex_);
    return times_.size();
  }
  double last() const {
    const std::scoped_lock lock(mutex_);
    return times_.back();
  }

 private:
  mutable std::mutex mutex_;
  std::vector<double> times_;
  QMetaObject::Connection connection_;
};

/// The part of the timeline that scrolls.
QQuickItem* find_track_area(QQuickItem* item) {
  if (item->property("scrollX").isValid()) return item;
  for (QQuickItem* child : item->childItems()) {
    if (QQuickItem* found = find_track_area(child)) return found;
  }
  return nullptr;
}

bool cut_up(EditorSession& session, const QString& asset, int clips) {
  std::mt19937 random(1);  // always the same cuts
  const Ms whole = session.project().media().front().info.duration_ms;
  std::vector<OperationRequest> requests;
  Ms at = 0;
  for (int i = 0; i < clips; ++i) {
    const Ms length = std::min<Ms>(500 + static_cast<Ms>(random() % 7500), whole);
    const Ms from = static_cast<Ms>(random()) % std::max<Ms>(whole - length, 1);
    requests.push_back({"add_clip", object({{"asset_id", asset.toStdString()},
                                            {"timeline_start_ms", at},
                                            {"source_in_ms", from},
                                            {"source_out_ms", from + length}})});
    at += length;
  }
  // Nobody has to listen to it. The silence is still the clock.
  requests.push_back(
      {"update_track",
       object({{"track_id", track_id(main_track(session.document()))}, {"muted", true}})});
  return session.edit(requests).has_value();
}

/// Every picture of the library for 3 s.
bool put_in_a_row(EditorSession& session) {
  constexpr Ms kShown = 3000;
  std::vector<OperationRequest> requests;
  Ms at = 0;
  for (const MediaEntry& entry : session.project().media()) {
    requests.push_back({"add_clip", object({{"asset_id", entry.info.id},
                                            {"timeline_start_ms", at},
                                            {"source_in_ms", 0},
                                            {"source_out_ms", kShown}})});
    at += kShown;
  }
  return session.edit(requests).has_value();
}

/// As if someone said two words a second in the file.
bool add_captions(EditorSession& session) {
  FootageIndexes footage;
  for (const MediaEntry& entry : session.project().media()) {
    Sentence said{.start_ms = 0, .end_ms = entry.info.duration_ms, .text = "words", .words = {}};
    for (Ms at = 0; at + 450 <= entry.info.duration_ms; at += 500) {
      said.words.push_back({at, at + 450, " words"});
    }
    FootageLayers layers;
    layers.transcript = {.status = LayerStatus::ready,
                         .data = TranscriptData{.language = "en", .sentences = {said}}};
    footage[entry.info.id] = {entry.info.original_filename, layers};
  }
  const PlannedEdit plan =
      plan_captions(session.document(), footage,
                    {.track_id = "", .max_words = 3, .look = "highlight", .position = ""});
  return !plan.requests.empty() && session.edit(plan.requests).has_value();
}

int count_captions(const ProjectDocument& document) {
  const Track* track = caption_track(document);
  return track ? static_cast<int>(items_of(*track)->size()) : 0;
}

/// Gives all clips the speed and effects, and transitions between them.
bool change(EditorSession& session, const ProjectMeasurement& what) {
  rfl::Generic::Array all;
  for (const Clip& clip : *clips_of(main_track(session.document()))) all.emplace_back(clip.id);
  std::vector<OperationRequest> requests;
  if (what.speed_percent != 100) {
    requests.push_back({"set_clip_properties",
                        object({{"clip_ids", all}, {"speed_percent", what.speed_percent}})});
  }
  if (what.effects) {
    rfl::Generic::Array effects;
    for (const char* type : {"blur", "glow", "grain"}) effects.push_back(object({{"type", type}}));
    requests.push_back({"set_effects", object({{"clip_ids", all}, {"effects", effects}})});
  }
  if (what.persons) {
    const rfl::Generic::Array person{object({{"shape", "person"}})};
    requests.push_back(
        {"set_mask", object({{"clip_ids", all}, {"mask", object({{"areas", person}})}})});
  }
  if (!what.transition.empty()) {
    all.erase(all.begin());  // nothing comes before the first one
    requests.push_back(
        {"set_transition", object({{"clip_ids", all},
                                   {"type", what.transition},
                                   {"duration_ms", 500 * 100 / what.speed_percent}})});
  }
  return requests.empty() || session.edit(requests).has_value();
}

void measure_playing(EditorSession& session, double play_seconds, ProjectReport& report) {
  struct Shown {
    std::int64_t frame = 0;
    bool exact = false;
  };
  Playback& playback = *session.playback();
  std::vector<Shown> shown;  // written while the UI thread waits
  playback.seek(0);
  wait(1);
  playback.watch([&](std::int64_t frame, bool exact) { shown.push_back({frame, exact}); });
  playback.togglePlaying();
  wait(play_seconds);
  playback.pause();
  playback.watch(nullptr);

  std::map<std::int64_t, bool> frames;  // whether the right picture was shown
  for (const Shown& entry : shown) frames[entry.frame] = frames[entry.frame] || entry.exact;
  if (frames.size() < 2) return;
  const int fps = session.fps();
  const std::int64_t last = std::prev(frames.end())->first;
  for (std::int64_t frame = fps / 5; frame < last - fps / 5; ++frame) {
    ++report.frames_due;
    const auto found = frames.find(frame);
    if (found == frames.end() || !found->second) ++report.frames_dropped;
  }
  report.dropped_percent = 100.0 * report.frames_dropped / std::max(report.frames_due, 1);

  std::vector<double> late;
  for (const Clip& clip : *clips_of(main_track(session.document()))) {
    const std::int64_t first = project_frame(clip.timeline_start_ms, fps);
    if (first == 0 || first >= last) continue;
    const auto right = std::find_if(frames.lower_bound(first), frames.end(),
                                    [](const auto& entry) { return entry.second; });
    late.push_back(static_cast<double>((right == frames.end() ? last : right->first) - first) *
                   1000 / fps);
  }
  report.cuts_played = static_cast<int>(late.size());
  if (late.empty()) return;
  std::ranges::sort(late);
  report.after_cut_median_ms = late[late.size() / 2];
  report.after_cut_worst_ms = late.back();
  report.cuts_later_than_100_ms =
      static_cast<int>(std::ranges::count_if(late, [](double ms) { return ms > 100; }));
}

/// Calls `move` with 0 to 1 at every moment that the window could show something new.
Smoothness measure_moving(QQuickWindow* window, const std::function<void(double)>& move) {
  const WindowLog log(window);
  std::vector<double> times;
  const double start = SoundOutput::now();
  while (true) {
    const double moved = SoundOutput::now();
    if (moved - start >= kMoveSeconds) break;
    const std::size_t before = log.count();
    move((moved - start) / kMoveSeconds);
    // A drag that changes nothing, as between two places in a row of clips, draws nothing.
    const double working = SoundOutput::now() - moved;
    if (wait(0.1, [&] { return log.count() > before; })) {
      times.push_back((log.last() - moved) * 1000);
    } else {
      times.push_back(working * 1000);
    }
  }
  std::ranges::sort(times);
  if (times.empty()) return {};
  return {.pictures = static_cast<int>(log.count()),
          .median_ms = times[times.size() / 2],
          .worst_ms = times.back()};
}

void fail(const std::string& why) {
  std::cerr << why << "\n";
  QCoreApplication::exit(1);
}

}  // namespace

std::unique_ptr<KeyStore> no_keys() { return std::make_unique<NoKeys>(); }

void measure_project(AppController* app, QQuickWindow* window, const ProjectMeasurement& what) {
  const QTemporaryDir folder;
  const QUrl file = QUrl::fromLocalFile(folder.filePath("measure.vproj"));
  if (!app->create(file, 1920, 1080, what.fps)) return fail("can't make a project");
  QList<QUrl> files;
  for (const QString& path : what.files) files << QUrl::fromLocalFile(path);
  app->session()->library()->addFiles(files);
  const auto rows = [&] { return app->session()->library()->media()->rows(); };
  if (!wait(30, [&] { return std::ssize(rows()) == files.size(); })) {
    return fail("can't read the files");
  }
  if (!(what.stills ? put_in_a_row(*app->session())
                    : cut_up(*app->session(), rows().front().id, what.clips))) {
    return fail("can't make the clips");
  }
  const int clips = what.stills ? static_cast<int>(files.size()) : what.clips;
  const std::string measured =
      (what.stills ? QFileInfo(what.files.front()).path() : what.files.front()).toStdString();
  if (!change(*app->session(), what)) return fail("can't change the clips");
  if (what.captions && !add_captions(*app->session())) return fail("can't add captions");
  if (!what.while_indexing) {
    std::cerr << "waiting for the index\n";
    wait(1);
    wait(3600, [&] { return !app->indexer()->busy(); });
  }
  const auto outlook = [&] {
    return app->maker()->outlook(app->session()->needed_files(app->session()->document()));
  };
  if (what.persons) {
    std::cerr << "waiting for the outlines\n";
    wait(3600, [&] { return outlook().waiting.empty() || !outlook().failed.empty(); });
    if (!outlook().failed.empty()) return fail("can't cut out the persons");
  }
  if (what.only_export) {
    const EditorSession& session = *app->session();
    std::cerr << "exporting\n";
    const double start = SoundOutput::now();
    export_video({.document = session.document(),
                  .assets = session.context().assets,
                  .files = session.files(),
                  .output = folder.filePath("measure.mp4").toStdString(),
                  .made = app->maker()->made(session.needed_files(session.document()))},
                 [](double) { return true; });
    const ExportReport report{.file = measured,
                              .clips = clips,
                              .video_seconds = static_cast<double>(session.duration()) / 1000,
                              .export_seconds = SoundOutput::now() - start};
    std::cout << rfl::json::write(report, rfl::json::pretty) << "\n" << std::flush;
    QCoreApplication::exit(0);
    return;
  }
  ProjectReport report{.file = measured,
                       .clips = clips,
                       .while_indexing = what.while_indexing,
                       .speed_percent = what.speed_percent,
                       .transition = what.transition,
                       .effects = what.effects,
                       .persons = what.persons,
                       .fps = what.fps,
                       .captions = count_captions(app->session()->document())};

  std::cerr << "opening\n";
  app->closeProject();
  window->setFlag(Qt::WindowStaysOnTopHint);
  window->resize(1440, 900);
  window->show();
  window->raise();
  window->requestActivate();
  wait(1.5);
  {
    const WindowLog log(window);
    const double asked = SoundOutput::now();
    if (!app->open(file)) return fail("can't open the project");
    const std::size_t before = log.count();
    if (!wait(20, [&] { return log.count() > before + 1; })) {
      return fail("nothing was drawn: the window must be visible while measuring");
    }
    report.open_ms = (SoundOutput::now() - asked) * 1000;
  }
  wait(2);

  std::cerr << "playing\n";
  // All of a slideshow.
  const double seconds =
      what.stills ? static_cast<double>(app->session()->duration()) / 1000 : what.play_seconds;
  measure_playing(*app->session(), seconds, report);

  // Those of the project that was closed before are still there: this runs inside of an event.
  const auto controllers = window->findChildren<TimelineController*>();
  const auto found = std::ranges::find(controllers, app->session(), &TimelineController::session);
  TimelineController* controller = found == controllers.end() ? nullptr : *found;
  QQuickItem* area = find_track_area(window->contentItem());
  if (!controller || !area) return fail("there is no timeline");
  std::cerr << "scrolling\n";
  const double end = area->property("maxX").toDouble();
  report.scrolling = measure_moving(window, [&](double at) {
    QMetaObject::invokeMethod(area, "scrollTo", Q_ARG(QVariant, end * at), Q_ARG(QVariant, 0));
  });
  std::cerr << "dragging\n";
  const Clip clip = clips_of(main_track(app->session()->document()))->front();
  QMetaObject::invokeMethod(area, "scrollTo", Q_ARG(QVariant, 0), Q_ARG(QVariant, 0));
  const double middle =
      to_px((clip.timeline_start_ms + end_ms(clip)) / 2, controller->px_per_second());
  const ProjectDocument& document = app->session()->document();
  const auto rows_shown = displayed_tracks(document);
  const auto row = std::ranges::find(rows_shown, &main_track(document)) - rows_shown.begin();
  const double y = kZoneHeight + (static_cast<double>(row) + 0.5) * kRowHeight;
  controller->press(middle, y);
  report.dragging = measure_moving(
      window, [&](double at) { controller->move(middle + 10 + 800 * at, y, false); });
  report.drag_refused = controller->rejection().toStdString();
  controller->cancel();

  std::cout << rfl::json::write(report, rfl::json::pretty) << "\n" << std::flush;
  QCoreApplication::exit(0);
}

}  // namespace editor
