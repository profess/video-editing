// An open project with media in it, for tests of what the window binds to.
#pragma once

#include <gtest/gtest.h>
#include <unistd.h>

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QGuiApplication>
#include <QSettings>
#include <QStandardPaths>
#include <functional>
#include <utility>

#include "app/app_controller.hpp"
#include "app/editor/timeline_controller.hpp"
#include "support.hpp"

namespace {

namespace fs = std::filesystem;
using editor::AppController;
using editor::EditorSession;
using editor::ItemRow;
using editor::TimelineController;
using editor::TrackRow;

const fs::path kMedia = fs::path(FIXTURES_DIR) / "media";
/// Of footage.mkv, in ms.
constexpr int kLength = 7521;
constexpr int kRow = editor::kRowHeight;
constexpr int kZone = editor::kZoneHeight;

/// Tests must never touch the user's Keychain.
struct FakeKeys : editor::KeyStore {
  std::string stored;
  bool has_key() const override { return !stored.empty(); }
  std::optional<std::string> key() const override {
    return stored.empty() ? std::nullopt : std::optional(stored);
  }
  bool set_key(const std::string& key) override {
    stored = key;
    return true;
  }
};

class Application : public testing::Environment {
  void SetUp() override {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    // Set but empty, so that a development build doesn't look in .env either.
    for (const char* name : {"NRP_API_KEY", "NRP_BASE_URL", "LLM_AGENT_MODEL", "LLM_VISION_MODEL",
                             "LLM_AGENT_VISION", "WHISPER_CPP_MODEL", "WHISPER_CPP_VAD_MODEL"}) {
      qputenv(name, "");
    }
    static int count = 1;
    static char name[] = "tests";
    static char* arguments[] = {name};
    new QGuiApplication(count, arguments);  // never deleted: Qt can't be taken down after main()
    QCoreApplication::setOrganizationName(QStringLiteral("video-editor-tests"));
    QCoreApplication::setApplicationName(QString::number(getpid()));
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QStandardPaths::setTestModeEnabled(true);
  }
  void TearDown() override {
    QFile::remove(QSettings().fileName());
    QDir(QStandardPaths::writableLocation(QStandardPaths::CacheLocation)).removeRecursively();
  }
};
const auto* const kApplication = testing::AddGlobalTestEnvironment(new Application);

QUrl url(const fs::path& path) {
  return QUrl::fromLocalFile(QString::fromStdString(path.string()));
}

/// Lets queued calls run until `done`.
bool wait(const std::function<bool()>& done) {
  QElapsedTimer timer;
  timer.start();
  while (!done() && timer.elapsed() < 30'000) {
    QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
  }
  return done();
}

/// An open 30 fps project with the two fixture videos and the sound file in its library.
class Editor : public testing::Test {
 protected:
  void SetUp() override {
    folder = fs::temp_directory_path() / ("app-test-" + std::to_string(getpid()));
    fs::remove_all(folder);
    fs::create_directories(folder);
    QObject::connect(&app, &AppController::message, [this](const QString& text) { said << text; });
    ASSERT_TRUE(app.create(url(folder / "Holiday"), 1280, 720, 30));
    listen();
    session().library()->addFiles(
        {url(kMedia / "footage.mkv"), url(kMedia / "rotated.mp4"), url(kMedia / "sound.m4a")});
    ASSERT_TRUE(wait([&] { return session().library()->media()->rowCount() == 3; }));
    footage = session().library()->media()->rows()[0].id;
    sound = session().library()->media()->rows()[2].id;
    timeline.set_session(&session());
  }
  void TearDown() override {
    app.closeProject();
    fs::remove_all(folder);
  }

  void listen() {
    QObject::connect(&session(), &EditorSession::message,
                     [this](const QString& text) { said << text; });
  }
  EditorSession& session() { return *app.session(); }
  const std::vector<TrackRow>& rows() { return session().tracks()->rows(); }
  std::vector<std::pair<int, int>> places(std::size_t row) {
    std::vector<std::pair<int, int>> result;
    for (const ItemRow& item : rows().at(row).items->rows()) {
      result.emplace_back(item.start_ms, item.duration_ms);
    }
    return result;
  }
  /// The middle of a row in the track area.
  static double y(int row) { return kZone + kRow * (row + 0.5); }
  void drag(double from_x, double from_y, double to_x, double to_y, bool shift = false) {
    timeline.press(from_x, from_y);
    timeline.move(to_x, to_y, shift);
    timeline.release();
  }

  using Places = std::vector<std::pair<int, int>>;
  fs::path folder;
  AppController app{std::make_unique<FakeKeys>()};
  TimelineController timeline;
  QStringList said;
  QString footage, sound;
};

}  // namespace
