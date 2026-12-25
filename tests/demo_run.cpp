// The demo script (DEMO.md, S1 to S7) in the real window, with the real models:
//
//   demo_run <folder with talk.mp4 and broll.mp4> <folder for results>
//
// Not part of ctest: it needs the network, a key (.env, as in development builds) and the speech
// model. Prints one line per step; exits with 1 at the first that fails.
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QStandardPaths>
#include <QTest>
#include <cstdio>
#include <filesystem>
#include <stdexcept>

#include "app/app_controller.hpp"
#include "app/background/export_controller.hpp"

extern "C" {
#include <libavutil/log.h>
}
#include <whisper.h>

namespace {

namespace fs = std::filesystem;

struct NoKeys : editor::KeyStore {
  bool has_key() const override { return false; }
  std::optional<std::string> key() const override { return std::nullopt; }
  bool set_key(const std::string&) override { return false; }
};

QUrl url(const fs::path& path) {
  return QUrl::fromLocalFile(QString::fromStdString(path.string()));
}

void check(bool good, const QString& what) {
  if (!good) throw std::runtime_error(what.toStdString());
}

class Demo {
 public:
  explicit Demo(fs::path results) : results_(std::move(results)) {
    engine_.setInitialProperties({{"app", QVariant::fromValue(&app_)}});
    engine_.loadFromModule("Editor", "Main");
    check(!engine_.rootObjects().isEmpty(), "the window did not open");
    window_ = qobject_cast<QQuickWindow*>(engine_.rootObjects().first());
  }
  ~Demo() { app_.closeProject(); }

  void run(const fs::path& clips) {
    step("S1 import and index", [&] {
      fs::remove(results_ / "Demo.vproj");
      check(app_.create(url(results_ / "Demo"), 1920, 1080, 60), "no project");
      session().library()->addFiles({url(clips / "talk.mp4"), url(clips / "broll.mp4")});
      wait([&] { return session().library()->media()->rowCount() == 2; }, 30);
      session().addToTimeline(session().library()->media()->rows()[0].id);
      wait([&] { return !app_.indexer()->busy(); }, 600);
      for (const editor::MediaRow& row : session().library()->media()->rows()) {
        check(row.index_state == "ready", row.name + ": " + row.index_detail);
      }
    });
    const auto length = session().duration();
    step("S2 plan: silences and fillers", [&] {
      agent().set_plan(true);
      ask("Cut all the silences and the ums and uhs");
      check(turn().open && !turn().changes.isEmpty(), "nothing to review");
      agent().showProposed(true);
      check(session().proposed() && session().duration() < length, "the proposal is not shorter");
      session().playback()->seek(session().duration() / 2);
      shot("S2-proposed");
      agent().showProposed(false);
      check(session().duration() == length, "the project was changed before Apply");
      agent().apply();
      check(turn().status == "applied" && session().duration() < length, "not applied");
    });
    step("S3 undo and redo", [&] {
      agent().undo(turn().id);
      check(session().duration() == length && turn().status == "undone", "not undone");
      session().redo();
      check(turn().status == "applied", "not redone");
    });
    step("S4 B-roll over a phrase", [&] {
      agent().set_plan(false);
      ask("Put the B-roll over the part where I say the second trick is to start with your best "
          "line");
      const editor::Clip* broll = clip_of(1);
      check(broll, "no B-roll on the timeline");
      session().playback()->seek(broll->timeline_start_ms + 500);
      shot("S4-broll");
    });
    step("S5 title", [&] {
      ask("Add a title 'Three editing tricks' for the first 3 seconds");
      session().playback()->seek(1000);
      shot("S5-title");
    });
    step("S6 ripple trim by hand", [&] {
      const auto before = session().duration();
      const editor::Clip* last = nullptr;
      for (const editor::Clip& clip : *editor::clips_of(editor::main_track(session().document()))) {
        if (editor::duration_ms(clip) > 1500) last = &clip;
      }
      check(last, "no clip to trim");
      session().select(QString::fromStdString(last->id));
      session().trimClip("source_out_ms", last->source_out_ms - 1000, true);
      check(session().duration() < before, "not shorter");
    });
    step("S7 export", [&] {
      editor::ExportController exporter;
      exporter.set_session(&session());
      const fs::path file = results_ / "demo.mp4";
      exporter.start(url(file));
      wait([&] { return exporter.state() != "running"; }, 600);
      check(exporter.state() == "done", exporter.error());
      const auto facts = editor::probe(file);
      check(std::abs(facts.duration_ms - session().duration()) < 100, "wrong length");
      check(facts.width == 1920 && facts.has_audio, "wrong size or no sound");
    });
  }

 private:
  editor::EditorSession& session() { return *app_.session(); }
  editor::AgentController& agent() { return *app_.agent(); }
  editor::TurnRow turn() { return agent().turns()->rows().back(); }

  template <class Done>
  void wait(const Done& done, int seconds) {
    check(QTest::qWaitFor(done, seconds * 1000), "took too long");
  }
  void ask(const char* prompt) {
    check(agent().send(prompt), "could not send the request");
    wait([&] { return !agent().busy(); }, 320);
    check(turn().state == "done" && !turn().operations.isEmpty(), turn().reply);
  }
  /// The first clip of a library file.
  const editor::Clip* clip_of(std::size_t media) {
    const std::string id = session().project().media().at(media).info.id;
    for (const editor::Track& track : session().document().tracks) {
      const auto* clips = editor::clips_of(track);
      if (!clips) continue;
      for (const editor::Clip& clip : *clips) {
        if (clip.asset_id == id) return &clip;
      }
    }
    return nullptr;
  }
  void shot(const char* name) {
    QTest::qWait(500);
    window_->grabWindow().save(QString::fromStdString((results_ / name).string()) + ".png");
  }
  template <class Do>
  void step(const char* name, const Do& run) {
    QElapsedTimer timer;
    timer.start();
    try {
      run();
    } catch (const std::exception& error) {
      shot("failed");
      throw std::runtime_error(std::string(name) + ": " + error.what());
    }
    std::printf("ok  %-32s %5.1f s\n", name, static_cast<double>(timer.elapsed()) / 1000);
    std::fflush(stdout);
  }

  fs::path results_;
  editor::AppController app_{std::make_unique<NoKeys>()};
  QQmlApplicationEngine engine_;
  QQuickWindow* window_ = nullptr;
};

}  // namespace

int main(int count, char** arguments) {
  const QGuiApplication application(count, arguments);
  QCoreApplication::setOrganizationName("video-editor-demo");
  QCoreApplication::setApplicationName("demo");
  QQuickStyle::setStyle("Basic");
  av_log_set_level(AV_LOG_QUIET);
  whisper_log_set([](ggml_log_level, const char*, void*) {}, nullptr);
  if (count != 3) {
    std::fprintf(stderr, "usage: demo_run <folder with talk.mp4 and broll.mp4> <results>\n");
    return 2;
  }
  try {
    fs::create_directories(arguments[2]);
    Demo(fs::absolute(arguments[2])).run(fs::absolute(arguments[1]));
  } catch (const std::exception& error) {
    std::fprintf(stderr, "FAILED  %s\n", error.what());
    return 1;
  }
  return 0;
}
