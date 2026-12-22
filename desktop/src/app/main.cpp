// The app. For now it is the window of the playback test (plan 13 §4.1):
//
//   editor [video]             opens the window
//   editor --measure <video>   measures playback, prints JSON and quits
#include <QCommandLineParser>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QTimer>
#include <QUrl>

#include "app/measure.hpp"
#include "app/player_controller.hpp"

int main(int count, char** arguments) {
  const QGuiApplication app(count, arguments);
  QCommandLineParser parser;
  parser.addHelpOption();
  parser.addPositionalArgument("video", "The video to open.");
  const QCommandLineOption measuring("measure", "Measure playback, print JSON and quit.");
  parser.addOption(measuring);
  parser.process(app);
  const QStringList files = parser.positionalArguments();
  if (parser.isSet(measuring) && files.isEmpty()) parser.showHelp(2);

  QQmlApplicationEngine engine;
  engine.loadFromModule("Editor", "Main");
  if (engine.rootObjects().isEmpty()) return 1;
  auto* controller =
      engine.rootObjects().first()->property("controller").value<editor::PlayerController*>();
  if (!files.isEmpty()) {
    QTimer::singleShot(0, controller,
                       [controller, file = files.first(), measure = parser.isSet(measuring)] {
                         if (measure) {
                           editor::measure(controller, file);
                         } else {
                           controller->open(QUrl::fromLocalFile(file));
                         }
                       });
  }
  return QGuiApplication::exec();
}
