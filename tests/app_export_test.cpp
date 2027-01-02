// The window's side of plan 26: exporting with options, another size, and caption files.
#include <fstream>

#include "app/background/export_controller.hpp"
#include "document/generic.hpp"
#include "editor_fixture.hpp"

namespace {

using editor::ExportController;

struct Exporting : Editor {
  void SetUp() override {
    Editor::SetUp();
    QSettings().clear();
    exporter.set_session(&session());
  }
  void TearDown() override {
    exporter.set_session(nullptr);
    Editor::TearDown();
  }
  QUrl file(const char* name) const { return url(folder / name); }
  void write(const char* name, const std::string& content) const {
    std::ofstream(folder / name, std::ios::binary) << content;
  }
  const std::vector<editor::TextItem>& captions() {
    return *editor::items_of(*editor::caption_track(session().document()));
  }

  ExportController exporter;
};

TEST_F(Exporting, TakesOptions) {
  session().addToTimeline(footage);
  const QVariantMap options{{"kind", "movie"},
                            {"codec", "hevc"},
                            {"short_side", 360},
                            {"range_start_ms", 1000},
                            {"range_end_ms", 1500.0}};
  const QVariantMap facts = exporter.describe(options);
  EXPECT_EQ(facts["width"], 640);
  EXPECT_EQ(facts["height"], 360);
  EXPECT_EQ(facts["duration_ms"], 500);
  EXPECT_EQ(facts["extension"], "mp4");
  EXPECT_EQ(facts["problem"], "");
  exporter.start(file("film.mp4"), options);
  ASSERT_TRUE(wait([&] { return exporter.state() != "running"; }));
  ASSERT_EQ(exporter.state(), "done") << exporter.error().toStdString();
  const editor::MediaFacts film = editor::probe(folder / "film.mp4");
  EXPECT_EQ(film.width, 640);
  EXPECT_NEAR(static_cast<double>(film.duration_ms), 500, 25);

  // The range belongs to this project only.
  EXPECT_EQ(exporter.lastOptions(),
            (QVariantMap{{"kind", "movie"}, {"codec", "hevc"}, {"short_side", 360}}));
}

TEST_F(Exporting, DescribesTheSavedProject) {
  session().addToTimeline(footage);
  editor::ProjectDocument tall = session().document();
  tall.settings.width = editor::IntBetween<16, 3840>(720);
  tall.settings.height = editor::IntBetween<16, 3840>(1280);
  session().show_proposal(tall);
  EXPECT_EQ(session().canvas_width(), 720);
  EXPECT_EQ(exporter.describe({})["width"], 1280);
  EXPECT_EQ(exporter.describe({})["sizes"].toList().first().toMap()["label"],
            "As the project (1280 × 720)");
  session().show_proposal(std::nullopt);
  EXPECT_EQ(session().canvas_width(), 1280);
}

TEST_F(Exporting, SaysWhatIsWrong) {
  session().addText();
  EXPECT_EQ(exporter.describe({{"kind", "sound"}})["problem"], "There is no sound to export.");
  const QString track = exporter.caption_tracks().first().toMap()["value"].toString();
  const QVariantMap options{{"captions", "srt"}, {"caption_track", track}};
  EXPECT_EQ(exporter.describe(options, file("a.mp4"))["caption_file_exists"], false);
  write("a.srt", "x");
  EXPECT_EQ(exporter.describe(options, file("a.mp4"))["caption_file_exists"], true);
  EXPECT_EQ(exporter.describe(options, file("b.mp4"))["caption_file_exists"], false);
}

TEST_F(Exporting, SavesAPictureWithAMessage) {
  session().addToTimeline(footage);
  exporter.start(file("still.png"), {{"kind", "picture"}, {"range_start_ms", 1000}});
  ASSERT_TRUE(wait([&] { return said.contains("Saved the picture as still.png."); }));
  EXPECT_EQ(exporter.state(), "");
  EXPECT_TRUE(fs::exists(folder / "still.png"));
  EXPECT_TRUE(exporter.lastOptions().isEmpty());
}

TEST_F(Exporting, ChangesTheSize) {
  session().addToTimeline(footage);
  int changes = 0;
  QObject::connect(&session(), &EditorSession::documentChanged, [&] { ++changes; });
  EXPECT_TRUE(session().canResize(720, 1280));
  EXPECT_FALSE(session().canResize(1280, 720));
  EXPECT_FALSE(session().canResize(721, 1280));
  EXPECT_FALSE(session().canResize(3842, 1280));
  session().resize(720, 1280);
  EXPECT_EQ(session().canvas_width(), 720);
  EXPECT_EQ(session().canvas_height(), 1280);
  EXPECT_EQ(changes, 1);
  // 16:9 is 720 x 405 there, and 1280 / 405 = 3.1605.
  session().select(rows().back().items->rows().front().id);
  EXPECT_EQ(session().selection()["scalePercent"], 317);
  session().undo();
  EXPECT_EQ(session().canvas_width(), 1280);
  EXPECT_EQ(session().selection()["scalePercent"], 100);
}

TEST_F(Exporting, MakesAVerticalCopy) {
  session().addToTimeline(footage);
  exporter.set_session(nullptr);
  timeline.set_session(nullptr);
  app.duplicateResized(file("Holiday vertical"), 1080, 1920);
  EXPECT_EQ(session().title(), "Holiday vertical");
  EXPECT_EQ(session().canvas_height(), 1920);
  ASSERT_TRUE(app.open(file("Holiday.vproj")));
  EXPECT_EQ(session().canvas_width(), 1280);
  ASSERT_TRUE(app.open(file("Holiday vertical.vproj")));
  EXPECT_EQ(session().canvas_width(), 1080);
}

// --- caption files ---

TEST_F(Exporting, AddsCaptionsFromAFile) {
  write("a.srt",
        "1\n00:00:01,000 --> 00:00:02,000\nHello\n\n2\n00:00:03,000 --> 00:00:03,001\nshort\n");
  session().addCaptionsFrom(file("a.srt"));
  ASSERT_EQ(captions().size(), 2U);
  EXPECT_EQ(captions()[0].text, "Hello");
  EXPECT_EQ(captions()[0].timeline_start_ms, 1000);
  EXPECT_EQ(captions()[1].duration_ms, 34);                           // one frame
  EXPECT_EQ(editor::raw(captions()[0].style.value().font_size), 36);  // 5 % of 720
  EXPECT_TRUE(said.last().startsWith("Added 2 ")) << said.last().toStdString();

  write("b.vtt", "WEBVTT\n\n00:05.000 --> 00:06.000\nOther\n");
  session().addCaptionsFrom(file("b.vtt"));
  ASSERT_EQ(captions().size(), 1U);
  session().undo();
  EXPECT_EQ(captions().size(), 2U);
}

TEST_F(Exporting, AddsManyAndLongCaptions) {
  std::string content;
  for (int i = 0; i < 600; ++i) {
    std::array<char, 80> time{};
    std::snprintf(time.data(), time.size(), "00:%02d:%02d,000 --> 00:%02d:%02d,900\n", i / 60,
                  i % 60, i / 60, i % 60);
    content += time.data() +
               (i == 7   ? std::string(199, 'a') + " tail"
                : i == 8 ? "1\n2\n3\n4"
                : i == 9 ? std::string(250, 'b')
                         : "x" + std::to_string(i)) +
               "\n\n";
  }
  write("long.srt", content);
  session().addCaptionsFrom(file("long.srt"));
  ASSERT_EQ(captions().size(), 600U);
  EXPECT_EQ(captions()[7].text, std::string(199, 'a'));
  EXPECT_EQ(captions()[8].text, "1\n2\n3");
  EXPECT_EQ(captions()[9].text, std::string(200, 'b'));
  EXPECT_EQ(captions()[599].text, "x599");
  EXPECT_EQ(said.last(), "Added 600 captions. 3 were too long and lost their end.");
  session().undo();
  EXPECT_EQ(editor::caption_track(session().document()), nullptr);
}

TEST_F(Exporting, RefusesFilesWithoutCaptions) {
  write("a.srt", "Hello");
  session().addCaptionsFrom(file("a.srt"));
  EXPECT_EQ(said.last(), "a.srt: This is not a caption file.");
  session().addCaptionsFrom(file("gone.srt"));
  EXPECT_EQ(said.last(), "gone.srt can't be read.");
  write("b.vtt", "WEBVTT\n\n00:01.000 --> 00:02.000\n\n");
  session().addCaptionsFrom(file("b.vtt"));
  EXPECT_EQ(said.last(), "There are no captions in b.vtt.");
  EXPECT_FALSE(session().can_undo());
}

}  // namespace
