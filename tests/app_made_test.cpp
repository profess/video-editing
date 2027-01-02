// Files made from originals in the background (plan 29 §4.4): the maker, the cache's room, and an
// export that waits.
#include <set>

#include "app/background/export_controller.hpp"
#include "document/processing.hpp"
#include "editor_fixture.hpp"
#include "media/media_file.hpp"

namespace {

class Made : public Editor {
 protected:
  void SetUp() override {
    Editor::SetUp();
    // Each test makes its own files.
    app.made_files()->cache().trim(0, {});
    // No clip waits for an index.
    ASSERT_TRUE(wait([&] { return !app.indexer()->busy() && !wants_any(); }, 60'000));
    session().addToTimeline(footage);
    clip = session().selected_id();
    exporter.set_session(&session());
    exporter.set_maker(app.maker());
  }

  static bool wait(const std::function<bool()>& done, int ms = 20'000) {
    QElapsedTimer timer;
    timer.start();
    while (!done() && timer.elapsed() < ms) {
      QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
    }
    return done();
  }
  bool wants_any() {
    for (const auto& entry : session().project().media()) {
      if (app.indexer()->wants(entry.info.id)) return true;
    }
    return false;
  }
  void improve(const QVariantMap& changes) { session().changeProcessing(changes); }
  std::vector<editor::NeededFile> needed() { return session().needed_files(session().document()); }
  /// How many of the files that the document needs are there.
  std::size_t there() {
    std::size_t count = 0;
    for (const auto& file : needed()) count += app.made_files()->cache().find(file.request) ? 1 : 0;
    return count;
  }
  QVariantMap state() { return app.maker()->stateOf(clip); }
  QUrl film() const { return url(folder / "film.mp4"); }
  bool ended() { return exporter.state() != "waiting" && exporter.state() != "running"; }
  editor::Ms film_length() const { return editor::probe(folder / "film.mp4").duration_ms; }

  QString clip;
  editor::ExportController exporter;
};

TEST_F(Made, MakesWhatTheDocumentNeeds) {
  EXPECT_TRUE(state().isEmpty());
  improve({{"deinterlace", true}});
  EXPECT_EQ(session().selection()["deinterlace"], true);
  EXPECT_FALSE(state()["text"].toString().isEmpty());
  EXPECT_EQ(state()["failed"], false);
  ASSERT_TRUE(wait([&] { return there() == 1; }));
  EXPECT_TRUE(wait([&] { return state().isEmpty(); }));
  // Undone and done again it is there at once.
  session().undo();
  EXPECT_TRUE(needed().empty());
  session().redo();
  EXPECT_EQ(there(), 1U);
  // Both halves of a split clip use it.
  session().playback()->seek(2000);
  session().split();
  EXPECT_EQ(needed().size(), 2U);
  EXPECT_EQ(there(), 2U);
  EXPECT_TRUE(said.isEmpty()) << said.join("\n").toStdString();
}

TEST_F(Made, StopsWhatNobodyNeedsAnyMore) {
  improve({{"stabilise_percent", 50}});
  ASSERT_TRUE(wait([&] { return state()["text"].toString().startsWith("Preparing"); }));
  const auto first = needed().front();
  improve({{"stabilise_percent", 0}, {"picture_noise_percent", 30}});
  ASSERT_TRUE(wait([&] { return there() == 1; }));
  EXPECT_FALSE(app.made_files()->cache().find(first.request));
}

TEST_F(Made, MakesAProposalToo) {
  auto proposal = session().project().document();
  editor::clips_of(proposal.tracks.at(0))->at(0).processing =
      std::optional(editor::Processing{.deinterlace = std::optional(true)});
  session().show_proposal(proposal);
  EXPECT_TRUE(wait([&] { return there() == 1; }));
  session().show_proposal(std::nullopt);
}

TEST_F(Made, SaysWhyAFileCannotBeMade) {
  improve({{"deinterlace", true}});
  // As if it had failed before; that is remembered.
  const auto file = needed().front();
  ASSERT_TRUE(wait([&] { return there() == 1; }));
  const std::string name = app.made_files()->cache().name(file.request).value();
  app.made_files()->failures()[name] = "the reason";
  app.made_files()->cache().trim(0, {});
  session().playback()->seek(0);
  EXPECT_EQ(state()["failed"], true);
  EXPECT_EQ(state()["text"].toString(), "The clip could not be improved: the reason");

  exporter.start(film());
  ASSERT_TRUE(wait([&] { return ended(); }));
  EXPECT_EQ(exporter.state(), "failed");
  EXPECT_EQ(exporter.error(), "One clip could not be improved: the reason");
  EXPECT_TRUE(exporter.can_use_original());
  exporter.exportWithOriginal();
  ASSERT_TRUE(wait([&] { return ended(); }));
  EXPECT_EQ(exporter.state(), "done") << exporter.error().toStdString();
  EXPECT_FALSE(exporter.can_use_original());
}

TEST_F(Made, KeepsToItsRoom) {
  improve({{"deinterlace", true}});
  ASSERT_TRUE(wait([&] { return there() == 1; }));
  editor::MadeStorage& storage = *app.made_files();
  EXPECT_EQ(storage.limit(), 20);
  storage.set_limit(50);
  EXPECT_EQ(storage.limit(), 50);
  storage.set_limit(7);  // not one of the choices
  EXPECT_EQ(storage.limit(), 50);
  const auto request = needed().front().request;
  EXPECT_TRUE(storage.emptyNow());  // kept: the project needs it
  EXPECT_TRUE(storage.cache().find(request));
  session().undo();
  EXPECT_FALSE(storage.emptyNow());
  EXPECT_FALSE(storage.cache().find(request));
  EXPECT_EQ(storage.cache().size(), 0U);
}

// --- an export that waits ---

TEST_F(Made, ExportsTheProjectOfTheClick) {
  improve({{"deinterlace", true}});
  EXPECT_EQ(exporter.blocker(), "");
  EXPECT_EQ(exporter.preparing(), "Still preparing 1 clip…");
  exporter.start(film());
  ASSERT_EQ(exporter.state(), "waiting");
  const auto request = needed().front().request;
  // Neither another strength nor deleting the clip changes what is exported.
  improve({{"deinterlace", false}, {"picture_noise_percent", 40}});
  session().deleteSelection(false);
  EXPECT_EQ(session().duration(), 0);
  ASSERT_TRUE(wait([&] { return ended(); }, 60'000));
  EXPECT_EQ(exporter.state(), "done") << exporter.error().toStdString();
  EXPECT_NEAR(static_cast<double>(film_length()), kLength, 40);
  // It was made for the export, and nothing needs it now.
  EXPECT_TRUE(app.made_files()->cache().find(request));
  EXPECT_FALSE(app.made_files()->emptyNow());
}

TEST_F(Made, NeverStartsACancelledExport) {
  improve({{"deinterlace", true}});
  exporter.start(film());
  ASSERT_EQ(exporter.state(), "waiting");
  exporter.cancel();
  EXPECT_EQ(exporter.state(), "");
  ASSERT_TRUE(wait([&] { return there() == 1; }));
  wait([] { return false; }, 300);
  EXPECT_EQ(exporter.state(), "");
  EXPECT_FALSE(fs::exists(folder / "film.mp4"));
}

TEST_F(Made, DropsAWaitingExportWithItsProject) {
  improve({{"deinterlace", true}});
  exporter.start(film());
  ASSERT_EQ(exporter.state(), "waiting");
  ASSERT_TRUE(app.create(url(folder / "Other"), 1280, 720, 30));
  exporter.set_session(app.session());
  exporter.set_maker(app.maker());
  EXPECT_EQ(exporter.state(), "");
  wait([] { return false; }, 500);
  EXPECT_FALSE(fs::exists(folder / "film.mp4"));
}

TEST_F(Made, RefusesToExportWhatThisMacCannotMake) {
  session().set_can_smooth_motion(true);
  session().changeClip({{"speed_percent", 25}});
  improve({{"smooth_motion", true}});
  ASSERT_EQ(session().selection()["smoothMotion"], true);
  session().select({});
  // The same project on another Mac.
  session().set_can_smooth_motion(false);
  EXPECT_TRUE(needed().empty());  // nothing waits
  EXPECT_EQ(exporter.blocker(),
            "Smooth slow motion needs macOS 15.4. Switch it off for 1 clip to export.");
  exporter.start(film());
  EXPECT_EQ(exporter.state(), "");
  ASSERT_TRUE(exporter.can_select_blocking());
  exporter.selectBlocking();
  EXPECT_EQ(session().selected_ids(), QStringList{clip});
  // At full speed it changes nothing, so it blocks nothing, but it can still be taken away.
  session().changeClip({{"speed_percent", 100}});
  EXPECT_EQ(exporter.blocker(), "");
  session().changeClip({{"speed_percent", 50}});
  improve({{"smooth_motion", false}});
  EXPECT_EQ(exporter.blocker(), "");
  said.clear();
  improve({{"smooth_motion", true}});
  EXPECT_EQ(said, QStringList{"Smooth slow motion needs macOS 15.4."});
}

}  // namespace
