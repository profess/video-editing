// The app.
//
//   editor [project]                   opens the window
//   editor --playback-test [video]     the window of the playback test (plan 13 §4.1)
//   editor --measure <video>           measures playback, prints JSON and quits
//   editor --measure-backwards <video> measures decoding backwards and in a loop (plan 27 §4.7)
//   editor --measure-cuts <n> [--while-indexing] [--export] [--speed <percent>] [--transition
//   <type>]
//          [--effects] [--persons] [--captions] [--fps <n>] [--seconds <n>] <video>
//                                      the same for a project with n cuts (plan 15 §4.8)
//   editor --measure-stills [--export] [--effects] <folder>
//                                      the same for a slideshow of the pictures of a folder, 3 s
//                                      each, with a dissolve at every cut (plan 24 §4.9)
#include <QCommandLineParser>
#include <QDir>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQuickStyle>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>
#include <iostream>

#include "app/app_controller.hpp"
#include "app/playback_test/measure.hpp"
#include "app/playback_test/measure_project.hpp"
#include "app/playback_test/player_controller.hpp"
#include "engine/playback_test/measure_backwards.hpp"

extern "C" {
#include <libavutil/log.h>
}
#include <whisper.h>

namespace {

int run_playback_test(const QStringList& files, bool measure) {
  QQmlApplicationEngine engine;
  engine.loadFromModule("Editor", "PlaybackTest");
  if (engine.rootObjects().isEmpty()) return 1;
  auto* controller =
      engine.rootObjects().first()->property("controller").value<editor::PlayerController*>();
  if (!files.isEmpty()) {
    QTimer::singleShot(0, controller, [controller, file = files.first(), measure] {
      if (measure) {
        editor::measure(controller, file);
      } else {
        controller->open(QUrl::fromLocalFile(file));
      }
    });
  }
  return QGuiApplication::exec();
}

int run_editor(const QStringList& files) {
  editor::AppController controller;
  QQmlApplicationEngine engine;
  engine.setInitialProperties({{"app", QVariant::fromValue(&controller)}});
  engine.loadFromModule("Editor", "Main");
  if (engine.rootObjects().isEmpty()) return 1;
  if (!files.isEmpty()) controller.open(QUrl::fromLocalFile(files.first()));
  const int result = QGuiApplication::exec();
  controller.closeProject();  // while the window that shows it still exists
  return result;
}

/// Without the user's settings and key.
int run_project_measurement(const editor::ProjectMeasurement& what) {
  QGuiApplication::setApplicationName(QStringLiteral("Video Editor measurement"));
  QStandardPaths::setTestModeEnabled(true);
  editor::AppController controller(editor::no_keys());
  QQmlApplicationEngine engine;
  engine.setInitialProperties({{"app", QVariant::fromValue(&controller)}});
  engine.loadFromModule("Editor", "Main");
  if (engine.rootObjects().isEmpty()) return 1;
  auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
  QTimer::singleShot(0, window, [&] { editor::measure_project(&controller, window, what); });
  const int result = QGuiApplication::exec();
  controller.closeProject();
  return result;
}

}  // namespace

int main(int count, char** arguments) {
  const QGuiApplication app(count, arguments);
  QGuiApplication::setOrganizationName(QStringLiteral("video-editor"));
  QGuiApplication::setApplicationName(QStringLiteral("Video Editor"));
  QQuickStyle::setStyle(QStringLiteral("Basic"));  // drawn by us, so that it looks like the web app
  av_log_set_level(AV_LOG_QUIET);
  whisper_log_set([](ggml_log_level, const char*, void*) {}, nullptr);

  QCommandLineParser parser;
  parser.addHelpOption();
  parser.addPositionalArgument("file", "The project to open, or the video to test with.");
  const QCommandLineOption testing("playback-test", "Open the window of the playback test.");
  const QCommandLineOption measuring("measure", "Measure playback, print JSON and quit.");
  const QCommandLineOption cuts("measure-cuts", "Measure a project with this many cuts.", "n");
  const QCommandLineOption stills("measure-stills", "Measure a slideshow of a folder's pictures.");
  const QCommandLineOption indexing("while-indexing", "Measure while the video is indexed.");
  const QCommandLineOption exporting("export", "Measure only how long the export takes.");
  const QCommandLineOption backwards(
      "measure-backwards", "Measure decoding for playing backwards and in a loop, and quit.");
  const QCommandLineOption speed("speed", "Give all clips this speed.", "percent", "100");
  const QCommandLineOption transition("transition", "At every cut, such as dissolve.", "type");
  const QCommandLineOption captions("captions", "Show captions, two words a second.");
  const QCommandLineOption effects("effects", "Give all clips a blur, a glow and film grain.");
  const QCommandLineOption persons("persons", "Cut out the persons in all clips.");
  const QCommandLineOption fps("fps", "Of the project.", "n", "30");
  const QCommandLineOption seconds("seconds", "How long to play.", "n", "120");
  parser.addOptions({testing, measuring, cuts, stills, backwards, indexing, exporting, speed,
                     transition, effects, persons, captions, fps, seconds});
  parser.process(app);
  const QStringList files = parser.positionalArguments();
  if (parser.isSet(measuring) && files.isEmpty()) parser.showHelp(2);
  if (parser.isSet(measuring) || parser.isSet(testing)) {
    return run_playback_test(files, parser.isSet(measuring));
  }
  if (parser.isSet(stills)) {
    const QDir folder(files.value(0));
    QStringList pictures;
    for (const QString& name : folder.entryList(QDir::Files, QDir::Name)) {
      pictures << folder.filePath(name);
    }
    if (files.isEmpty() || pictures.isEmpty()) parser.showHelp(2);
    return run_project_measurement({.files = pictures,
                                    .stills = true,
                                    .only_export = parser.isSet(exporting),
                                    .transition = "dissolve",
                                    .effects = parser.isSet(effects)});
  }
  if (parser.isSet(backwards)) {
    if (files.isEmpty()) parser.showHelp(2);
    std::cout << editor::measure_backwards(files.front().toStdString()) << '\n';
    return 0;
  }
  if (parser.isSet(cuts)) {
    if (files.isEmpty()) parser.showHelp(2);
    return run_project_measurement({.files = {files.first()},
                                    .clips = parser.value(cuts).toInt() + 1,
                                    .while_indexing = parser.isSet(indexing),
                                    .only_export = parser.isSet(exporting),
                                    .speed_percent = parser.value(speed).toInt(),
                                    .transition = parser.value(transition).toStdString(),
                                    .effects = parser.isSet(effects),
                                    .captions = parser.isSet(captions),
                                    .persons = parser.isSet(persons),
                                    .fps = parser.value(fps).toInt(),
                                    .play_seconds = parser.value(seconds).toInt()});
  }
  return run_editor(files);
}
