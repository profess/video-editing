// The app.
//
//   editor [project]                   opens the window
//   editor --playback-test [video]     the window of the playback test (plan 13 §4.1)
//   editor --measure <video>           measures playback, prints JSON and quits
#include <QCommandLineParser>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQuickStyle>
#include <QTimer>
#include <QUrl>

#include "app/app_controller.hpp"
#include "app/playback_test/measure.hpp"
#include "app/playback_test/player_controller.hpp"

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
  parser.addOptions({testing, measuring});
  parser.process(app);
  const QStringList files = parser.positionalArguments();
  if (parser.isSet(measuring) && files.isEmpty()) parser.showHelp(2);
  if (parser.isSet(measuring) || parser.isSet(testing)) {
    return run_playback_test(files, parser.isSet(measuring));
  }
  return run_editor(files);
}
