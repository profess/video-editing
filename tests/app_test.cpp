// What the window binds to, without a window: commands, lists, drags and messages.
#include "document/generic.hpp"
#include "editor_fixture.hpp"

namespace {

TEST_F(Editor, NewProjectsLookLikeTheWebApps) {
  EXPECT_EQ(session().title(), "Holiday");
  EXPECT_TRUE(fs::exists(folder / "Holiday.vproj"));
  EXPECT_EQ(session().canvas_width(), 1280);
  EXPECT_EQ(session().fps(), 30);
  ASSERT_EQ(rows().size(), 2);
  EXPECT_EQ(rows()[0].kind, "overlay");
  EXPECT_TRUE(rows()[1].is_main);
  EXPECT_FALSE(rows()[1].can_delete);
  EXPECT_EQ(session().library()->media()->rows()[0].detail,
            QStringLiteral("0:07.521 · 320×180 · 30 fps"));
  EXPECT_EQ(session().library()->media()->rows()[2].detail, QStringLiteral("0:06 · audio only"));
}

TEST_F(Editor, RefusesFilesThatAreNoMedia) {
  std::ofstream(folder / "notes.txt") << "hello";
  session().library()->addFiles({url(folder / "notes.txt")});
  ASSERT_TRUE(wait([&] { return !said.isEmpty(); }));
  EXPECT_TRUE(said[0].startsWith("notes.txt: ")) << said[0].toStdString();
  EXPECT_EQ(session().library()->media()->rowCount(), 3);
}

TEST_F(Editor, AddsSplitsDeletesAndUndoes) {
  session().addToTimeline(footage);
  EXPECT_EQ(places(1), (Places{{0, kLength}}));
  EXPECT_EQ(session().selected_id(), rows()[1].items->rows()[0].id);

  session().playback()->seek(2000);
  session().split();
  EXPECT_EQ(places(1), (Places{{0, 2000}, {2000, kLength - 2000}}));
  EXPECT_EQ(session().selected_id(), rows()[1].items->rows()[1].id);

  session().select(rows()[1].items->rows()[0].id);
  session().deleteSelection(true);
  EXPECT_EQ(places(1), (Places{{0, kLength - 2000}}));
  EXPECT_EQ(session().selected_id(), "");

  session().undo();
  session().undo();
  session().undo();
  EXPECT_EQ(places(1), Places{});
  EXPECT_FALSE(session().can_undo());
  EXPECT_EQ(session().playback()->playhead_ms(), 0);  // it stays inside the project
  session().redo();
  EXPECT_EQ(places(1), (Places{{0, kLength}}));
  EXPECT_EQ(session().history()->rowCount(), 3);
  EXPECT_TRUE(session().history()->rows()[0].undone);
  EXPECT_FALSE(session().history()->rows()[2].undone);
}

TEST_F(Editor, SaysWhyNothingWasSplit) {
  session().split();
  EXPECT_EQ(said, QStringList{"Move the playhead inside a clip to split it."});
}

TEST_F(Editor, PutsSoundOnAnAudioTrack) {
  session().addToTimeline(sound);
  ASSERT_EQ(rows().size(), 3);
  EXPECT_EQ(rows()[2].kind, "audio");
  session().playback()->seek(6000);
  session().addToTimeline(sound);
  ASSERT_EQ(rows().size(), 3);
  EXPECT_EQ(places(2), (Places{{0, 6000}, {6000, 6000}}));
}

TEST_F(Editor, DragsClipsAndPreviewsThem) {
  session().addToTimeline(footage);  // 40 pixels per second: 301 pixels wide
  drag(100, y(1), 140, y(1));
  EXPECT_EQ(places(1), (Places{{1000, kLength}}));

  timeline.press(100, y(1));
  timeline.move(180, y(1), false);
  EXPECT_EQ(places(1), (Places{{3000, kLength}}));
  EXPECT_FALSE(timeline.dragged_id().isEmpty());
  timeline.cancel();
  EXPECT_EQ(places(1), (Places{{1000, kLength}}));
  timeline.release();  // of the button after Escape
  EXPECT_EQ(session().history()->rowCount(), 2);

  drag(41, y(1), 81, y(1));  // the left edge
  EXPECT_EQ(places(1), (Places{{2000, kLength - 1000}}));
  drag(340, y(1), 280, y(1));                    // the right edge
  EXPECT_EQ(places(1), (Places{{2000, 5033}}));  // on a frame
  EXPECT_EQ(session().history()->rowCount(), 4);
}

TEST_F(Editor, ZoomsOutUntilTheProjectFits) {
  timeline.setProperty("viewWidth", 1000);
  session().addToTimeline(footage);
  timeline.zoom(0.001);
  EXPECT_EQ(timeline.px_per_second(), 5);  // it fits long before
  ASSERT_TRUE(session().edit({{"add_text", editor::object({{"text", "End"},
                                                           {"timeline_start_ms", 7'190'000},
                                                           {"duration_ms", 10'000}})}}));
  timeline.zoom(0.001);
  EXPECT_NEAR(timeline.content_width(), 1000, 1);
}

TEST_F(Editor, TellsClicksFromDrags) {
  session().addToTimeline(footage);
  session().select("");
  drag(100, y(1), 102, y(1));
  EXPECT_FALSE(session().selected_id().isEmpty());
  EXPECT_EQ(session().history()->rowCount(), 1);
  timeline.press(120, y(0));  // empty space
  timeline.release();
  EXPECT_TRUE(session().selected_id().isEmpty());
  EXPECT_EQ(session().playback()->playhead_ms(), 3000);
}

TEST_F(Editor, DragsClipsOntoANewTrack) {
  session().addToTimeline(footage);
  timeline.press(100, y(1));
  timeline.move(140, 5, false);
  EXPECT_EQ(rows().size(), 2);  // no row jumps
  EXPECT_EQ(timeline.ghost()["kind"], "video");
  EXPECT_EQ(timeline.ghost()["startMs"], 1000);
  timeline.release();
  EXPECT_TRUE(timeline.ghost().isEmpty());
  ASSERT_EQ(rows().size(), 3);
  EXPECT_EQ(places(0), Places{});  // the text stays on top
  EXPECT_EQ(places(1), (Places{{1000, kLength}}));
  EXPECT_EQ(places(2), Places{});
}

TEST_F(Editor, SaysWhyADropIsRefused) {
  session().addToTimeline(footage);
  drag(100, y(1), 100, y(0));
  EXPECT_EQ(said, QStringList{"Clips can only move between tracks of the same kind."});
  EXPECT_EQ(places(1), (Places{{0, kLength}}));
}

TEST_F(Editor, DropsMediaAndMakesRoom) {
  session().addToTimeline(footage);
  EXPECT_TRUE(timeline.dragMedia(footage, 10, y(1)));
  ASSERT_EQ(rows()[1].items->rowCount(), 2);
  EXPECT_TRUE(rows()[1].items->rows()[0].ghost || rows()[1].items->rows()[1].ghost);
  timeline.dropMedia();
  EXPECT_EQ(places(1), (Places{{0, kLength}, {kLength, kLength}}));
  EXPECT_FALSE(timeline.dragMedia(footage, 10, y(0)));
  timeline.cancel();
  EXPECT_EQ(session().history()->rowCount(), 2);
}

TEST_F(Editor, EditsTextWithTheInspector) {
  session().addText();
  EXPECT_EQ(session().selection()["text"], "Title");
  EXPECT_EQ(session().selection()["position"], "bottom");
  session().changeText({{"text", "Hello"}});
  session().changeText({{"style", QVariantMap{{"position", "top"}, {"font_size", 90.0}}}});
  EXPECT_EQ(session().selection()["text"], "Hello");
  EXPECT_EQ(session().selection()["position"], "top");
  EXPECT_EQ(session().selection()["fontSize"], 90);
  EXPECT_EQ(session().selection()["color"], "#FFFFFF");
}

TEST_F(Editor, EditsClipsWithTheInspector) {
  session().addToTimeline(footage);
  session().trimClip("source_in_ms", 2000, true);
  EXPECT_EQ(places(1), (Places{{0, kLength - 2000}}));
  session().moveClip(1000);
  EXPECT_EQ(places(1), (Places{{1000, kLength - 2000}}));
  EXPECT_EQ(session().parseTime("1:02.5"), 62'500);
  EXPECT_EQ(session().parseTime("soon"), -1);
}

TEST_F(Editor, AnimatesAtThePlayhead) {
  session().addToTimeline(footage);
  EXPECT_EQ(session().selection()["animated"], QStringList());
  session().setKeyframe("scale_percent", 100);
  session().playback()->seek(4000);
  session().setKeyframe("scale_percent", 200);
  EXPECT_EQ(session().selection()["animated"], QStringList("scale_percent"));
  EXPECT_EQ(session().selection()["scalePercent"], 200.0);
  EXPECT_EQ(rows()[1].items->rows()[0].keyframes, (QVariantList{qint64{0}, qint64{4000}}));
  // The inspector follows the playhead.
  int changed = 0;
  QObject::connect(&session(), &editor::EditorSession::selectionChanged, [&] { ++changed; });
  session().playback()->seek(1000);
  EXPECT_EQ(changed, 1);
  EXPECT_EQ(session().selection()["scalePercent"], 125.0);
  session().removeAnimation("scale_percent");
  EXPECT_EQ(session().selection()["scalePercent"], 100);
  EXPECT_EQ(session().selection()["animated"], QStringList());
}

TEST_F(Editor, AddsATransition) {
  session().addToTimeline(footage);
  session().addToTimeline(footage);
  EXPECT_EQ(session().selection()["longestTransitionMs"], 0);  // it became the first
  session().select(rows()[1].items->rows()[1].id);
  EXPECT_EQ(session().selection()["longestTransitionMs"], kLength);
  EXPECT_EQ(session().selection()["transition"], "none");
  session().changeTransition("dissolve", 600);
  EXPECT_EQ(session().selection()["transition"], "dissolve");
  EXPECT_EQ(session().selection()["transitionMs"], 600);
  EXPECT_EQ(rows()[1].items->rows()[0].transition_ms, 0);
  EXPECT_EQ(rows()[1].items->rows()[1].transition_ms, 600);
  session().changeTransition("none", 600);
  EXPECT_EQ(session().selection()["transition"], "none");
}

TEST_F(Editor, ChangesHowAClipPlaysAndLooks) {
  session().addToTimeline(footage);
  EXPECT_EQ(session().selection()["trackKind"], "video");
  EXPECT_EQ(session().selection()["onMainTrack"], true);
  EXPECT_EQ(session().selection()["scalePercent"], 100);
  session().changeClip({{"speed_percent", 50.0}, {"ripple", true}, {"scale_percent", 30.0}});
  EXPECT_EQ(places(1), (Places{{0, 2 * kLength}}));
  EXPECT_EQ(session().selection()["speedPercent"], 50);
  EXPECT_EQ(session().selection()["scalePercent"], 30);
  EXPECT_TRUE(rows()[1].items->rows()[0].detail.startsWith("50 % · "));
  session().undo();
  EXPECT_EQ(places(1), (Places{{0, kLength}}));
  EXPECT_EQ(session().selection()["speedPercent"], 100);
  EXPECT_FALSE(rows()[1].items->rows()[0].detail.contains("%"));
}

TEST_F(Editor, ManagesTracks) {
  session().addTrack("video");
  ASSERT_EQ(rows().size(), 3);
  const QString added = rows()[0].kind == "video" ? rows()[0].id : rows()[1].id;
  const auto row_of = [&](const QString& id) {
    return std::ranges::find(rows(), id, &TrackRow::id) - rows().begin();
  };
  const auto before = row_of(added);
  session().moveTrack(added, before == 1);
  EXPECT_NE(row_of(added), before);
  session().changeTrack(added, {{"name", "B-roll"}, {"locked", true}});
  EXPECT_EQ(rows()[static_cast<std::size_t>(row_of(added))].name, "B-roll");
  EXPECT_FALSE(rows()[static_cast<std::size_t>(row_of(added))].can_delete);
  session().changeTrack(added, {{"locked", false}, {"hidden", true}});
  session().toggleSolo(added);
  EXPECT_TRUE(rows()[static_cast<std::size_t>(row_of(added))].solo);
  session().deleteTrack(added);
  EXPECT_EQ(rows().size(), 2);
}

TEST_F(Editor, ReopensAsItWas) {
  session().addToTimeline(footage);
  app.closeProject();
  EXPECT_EQ(app.session(), nullptr);
  ASSERT_TRUE(app.open(url(folder / "Holiday.vproj")));
  EXPECT_EQ(places(1), (Places{{0, kLength}}));
  EXPECT_TRUE(session().can_undo());
  const QVariantMap recent = app.recent_projects().value(0).toMap();
  EXPECT_EQ(recent["name"], "Holiday");
  EXPECT_FALSE(recent["missing"].toBool());
}

TEST_F(Editor, MarksMissingFilesAndFindsThemAgain) {
  fs::copy_file(kMedia / "footage.mkv", folder / "mine.mkv");
  session().library()->addFiles({url(folder / "mine.mkv")});
  ASSERT_TRUE(wait([&] { return session().library()->media()->rowCount() == 4; }));
  const QString id = session().library()->media()->rows()[3].id;
  session().addToTimeline(id);
  fs::rename(folder / "mine.mkv", folder / "moved.mkv");
  session().library()->checkMedia();
  EXPECT_TRUE(session().library()->media()->rows()[3].missing);
  EXPECT_EQ(session().playback()->note(), "mine.mkv: file missing");
  session().library()->locate(id, url(kMedia / "sound.m4a"));
  ASSERT_TRUE(wait([&] { return !said.isEmpty(); }));
  EXPECT_TRUE(session().library()->media()->rows()[3].missing);
  session().library()->locate(id, url(folder / "moved.mkv"));
  ASSERT_TRUE(wait([&] { return !session().library()->media()->rows()[3].missing; }));
  EXPECT_EQ(session().playback()->note(), "");
}

TEST_F(Editor, EditsNothingWhileAProposalIsShown) {
  session().addToTimeline(footage);
  editor::ProjectDocument proposal = session().project().document();
  editor::clips_of(editor::main_track(proposal))->clear();
  session().show_proposal(proposal);
  EXPECT_EQ(places(1), Places{});
  EXPECT_FALSE(session().can_undo());
  session().addText();
  session().undo();
  session().split();
  EXPECT_FALSE(timeline.dragMedia(footage, 0, y(1)));
  session().show_proposal(std::nullopt);
  EXPECT_EQ(places(1), (Places{{0, kLength}}));
  EXPECT_EQ(session().history()->rowCount(), 1);
}

TEST_F(Editor, PlaysAndStopsAtTheEnd) {
  session().addToTimeline(footage);
  session().playback()->seek(6500);
  session().playback()->togglePlaying();
  if (!session().playback()->playing()) GTEST_SKIP() << "this machine has no sound output";
  EXPECT_TRUE(wait([&] { return !session().playback()->playing(); }));
  EXPECT_EQ(session().playback()->playhead_ms(), kLength);
  session().playback()->step(-1);
  EXPECT_EQ(session().playback()->playhead_ms(), 7500);
}

}  // namespace
