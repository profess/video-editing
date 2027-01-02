// What the window binds to, without a window: commands, lists, drags and messages.
#include "document/effects.hpp"
#include "document/generic.hpp"
#include "document/properties.hpp"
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

TEST_F(Editor, ShowsPicturesForAnyLength) {
  session().library()->addFiles({url(kMedia / "turned.jpg")});
  const auto* media = session().library()->media();
  ASSERT_TRUE(wait([&] { return media->rowCount() == 4; }));
  EXPECT_EQ(media->rows()[3].detail, QStringLiteral("Picture · 20 × 40"));
  EXPECT_TRUE(media->rows()[3].is_still);
  EXPECT_FALSE(media->rows()[3].silent);

  session().addToTimeline(media->rows()[3].id);
  EXPECT_EQ(places(1), (Places{{0, 5000}}));
  EXPECT_EQ(rows()[1].items->rows()[0].detail, "");
  EXPECT_TRUE(session().selection()["still"].toBool());
  session().trimClip("source_out_ms", 20'000, true);
  EXPECT_EQ(places(1), (Places{{0, 20'000}}));
  // No person can be cut out of a photo, nor of photos and videos together.
  EXPECT_TRUE(session().selection()["anyStill"].toBool());
  session().addToTimeline(footage);
  EXPECT_FALSE(session().selection()["still"].toBool());
  EXPECT_FALSE(session().selection()["anyStill"].toBool());
  session().selectAll({rows()[1].items->rows()[0].id, rows()[1].items->rows()[1].id});
  EXPECT_TRUE(session().selection()["anyStill"].toBool());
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

TEST_F(Editor, SelectsAndDeletesSeveral) {
  for (int i = 0; i < 3; ++i) session().addToTimeline(footage);
  const Places before = places(1);
  const auto id = [&](std::size_t i) { return rows()[1].items->rows()[i].id; };
  const QStringList all = {id(0), id(1), id(2)};
  const auto click = [&](std::size_t i, bool toggle, bool range) {
    timeline.press((places(1)[i].first + 1000) * 0.04, y(1));
    timeline.release(toggle, range);
  };
  click(0, false, false);
  click(2, false, true);
  EXPECT_EQ(session().selected_ids().size(), 3);
  click(0, false, false);
  click(2, true, false);
  EXPECT_EQ(session().selected_ids(), (QStringList{all[0], all[2]}));
  EXPECT_EQ(session().selection()["clips"], 2);
  session().deleteSelection(true);
  EXPECT_EQ(places(1), (Places{{0, kLength}}));
  EXPECT_TRUE(session().selected_ids().isEmpty());
  session().undo();
  EXPECT_EQ(places(1), before);
}

TEST_F(Editor, CopiesClipsAndSelectsTheCopies) {
  session().addToTimeline(footage);
  const QString first = session().selected_id();
  session().copy();
  session().duplicate();
  EXPECT_EQ(places(1), (Places{{0, kLength}, {kLength, kLength}}));
  EXPECT_EQ(session().selected_ids(), QStringList{rows()[1].items->rows()[1].id});
  EXPECT_NE(session().selected_id(), first);
  EXPECT_EQ(session().can()["paste"], true);
  session().playback()->seek(0);
  session().paste();
  EXPECT_EQ(rows()[1].items->rowCount(), 3);
  session().undo();
  session().undo();
  session().undo();
  session().paste();
  EXPECT_EQ(said.last(), "The copied clip is no longer in the project.");
}

TEST_F(Editor, PastesOntoTheSelection) {
  session().addToTimeline(footage);
  session().addToTimeline(footage);
  const QString first = rows()[1].items->rows()[0].id;
  const QString second = rows()[1].items->rows()[1].id;
  session().select(first);
  session().changeClip({{"scale_percent", 40.0}, {"flip_x", true}});
  session().copy();
  session().select(second);
  EXPECT_EQ(session().selection()["flipX"], false);
  session().pasteProperties();
  EXPECT_EQ(session().selection()["scalePercent"], 40);
  EXPECT_EQ(session().selection()["flipX"], true);
}

TEST_F(Editor, ChangesSeveralAtOnce) {
  session().addToTimeline(footage);
  session().addToTimeline(footage);
  const QString first = rows()[1].items->rows()[0].id;
  const QString second = rows()[1].items->rows()[1].id;
  const auto types = [&](const QString& id) {
    session().select(id);
    QStringList names;
    for (const QVariant& effect : session().selection()["effects"].toList()) {
      names << effect.toMap()["type"].toString();
    }
    return names;
  };
  session().select(first);
  session().changeEffects({QVariantMap{{"type", "glow"}}});
  session().select(first);
  session().toggleSelected(second);
  session().changeEffects({QVariantMap{{"type", "blur"}}}, "add");
  EXPECT_EQ(types(first), (QStringList{"glow", "blur"}));
  EXPECT_EQ(types(second), QStringList{"blur"});
  session().undo();
  EXPECT_EQ(types(first), QStringList{"glow"});
  EXPECT_EQ(types(second), QStringList());

  session().toggleSelected(first);
  session().toggleDisabled();
  EXPECT_TRUE(rows()[1].items->rows()[0].disabled && rows()[1].items->rows()[1].disabled);
  session().toggleDisabled();
  EXPECT_FALSE(rows()[1].items->rows()[0].disabled || rows()[1].items->rows()[1].disabled);
  // The first of a track has nothing to dissolve from, and doesn't hold up the other.
  session().changeTransition({{"type", "dissolve"}, {"duration_ms", 600}});
  EXPECT_EQ(rows()[1].items->rows()[1].transition_ms, 600);
}

TEST_F(Editor, KnowsTheKeyframesOfAllSelected) {
  session().addToTimeline(footage);
  session().setKeyframe("scale_percent", 100);
  session().addToTimeline(footage);
  EXPECT_EQ(session().selection()["animated"], QStringList());
  session().selectTo(rows()[1].items->rows()[0].id == session().selected_id()
                         ? rows()[1].items->rows()[1].id
                         : rows()[1].items->rows()[0].id);
  EXPECT_EQ(session().selection()["animated"], QStringList("scale_percent"));
}

TEST_F(Editor, OverwritesWithADrop) {
  session().addToTimeline(footage);
  // Half as long as the clip it lands in, or the clip would be covered to its end.
  session().changeClip({{"speed_percent", 25.0}, {"ripple", true}});
  ASSERT_TRUE(timeline.dragMedia(footage, 200, y(1), true));
  timeline.dropMedia();
  EXPECT_EQ(places(1), (Places{{0, 5000}, {5000, kLength}, {5000 + kLength, 3 * kLength - 5000}}));
  EXPECT_EQ(session().selected_ids(), QStringList{rows()[1].items->rows()[1].id});
}

TEST_F(Editor, SlipsSlidesAndClosesGaps) {
  for (int i = 0; i < 3; ++i) {
    session().addToTimeline(footage);
    session().trimClip("source_in_ms", 2000, true);
    session().trimClip("source_out_ms", 5000, true);
  }
  ASSERT_EQ(places(1), (Places{{0, 3000}, {3000, 3000}, {6000, 3000}}));
  session().select(rows()[1].items->rows()[1].id);
  session().slip(10);
  const auto* slipped =
      editor::find_clip_in(session().document(), session().selected_id().toStdString());
  ASSERT_TRUE(slipped);
  EXPECT_EQ(slipped->source_in_ms, 2333);
  session().slide(-15);
  EXPECT_EQ(places(1), (Places{{0, 2500}, {2500, 3000}, {5500, 3500}}));
  session().deleteSelection(false);
  session().select(rows()[1].items->rows()[0].id);
  session().closeGaps();
  EXPECT_EQ(places(1), (Places{{0, 2500}, {2500, 3500}}));
  EXPECT_EQ(said, QStringList());
}

TEST_F(Editor, KnowsHowLoudAClipIs) {
  session().addToTimeline(footage);
  const auto levels = [&](int from, int to, int count) {
    return session().levels_of(session().selected_id().toStdString(), from, to, count);
  };
  ASSERT_TRUE(wait([&] { return !levels(0, 1000, 1).empty(); }));
  // The file is silent from 1 s to 2.2 s.
  EXPECT_GT(levels(0, 900, 1)[0], 0.5F);
  EXPECT_LT(levels(1500, 2000, 1)[0], 0.1F);
  EXPECT_EQ(levels(0, kLength, 300).size(), 300U);
  // Trimmed, the clip starts in that silence.
  session().trimClip("source_in_ms", 1400, true);
  EXPECT_LT(levels(100, 600, 1)[0], 0.1F);
}

TEST_F(Editor, ShowsTheLoudnessOfAClipThatRunsBackwards) {
  session().addToTimeline(footage);
  const std::string id = session().selected_id().toStdString();
  session().trimClip("source_out_ms", 3000, true);
  const auto levels = [&](int from, int to, int count) {
    return session().levels_of(id, from, to, count);
  };
  ASSERT_TRUE(wait([&] { return !levels(0, 3000, 1).empty(); }));
  const auto retime = [&](const nlohmann::json& params) {
    nlohmann::json all = params;
    all["clip_id"] = id;
    session().edit({{"retime_clip", generic(all)}});
  };
  const std::vector<float> forwards = levels(0, 3000, 6);  // bars of 500 ms
  const std::vector<float> small = levels(0, 3000, 60);
  retime({{"mode", "reverse"}});
  std::vector<float> mirrored = levels(0, 3000, 6);
  std::ranges::reverse(mirrored);
  for (std::size_t i = 0; i < 6; ++i) EXPECT_NEAR(mirrored[i], forwards[i], 0.05) << i;
  mirrored = levels(0, 3000, 60);
  // At the edges a bar may take the next window of 100 ms, so only in the middle of a part.
  EXPECT_GT(mirrored[10], 0.5F);
  EXPECT_LT(mirrored[30], 0.1F);  // 1.5 s: the silence
  EXPECT_GT(small[10], 0.5F);
  retime({{"mode", "reverse"}});
  session().trimClip("source_out_ms", 1000, true);
  retime({{"mode", "loop"}, {"times", 2}});
  EXPECT_EQ(levels(0, 1000, 10), levels(1001, 2001, 10));
  EXPECT_EQ(said, QStringList());
}

TEST_F(Editor, ShowsHowTimeRuns) {
  session().addToTimeline(footage);
  session().trimClip("source_out_ms", 1000, true);
  const auto item = [&] { return rows()[1].items->rows()[0]; };
  const auto selected = [&](const char* key) { return session().selection()[key]; };
  EXPECT_EQ(item().time_sign, "");
  EXPECT_EQ(selected("direction"), "forwards");
  EXPECT_TRUE(selected("speeds").toList().isEmpty());

  session().retime({{"mode", "reverse"}});
  EXPECT_EQ(item().time_sign, "rewind");
  EXPECT_EQ(selected("direction"), "backwards");
  EXPECT_EQ(selected("speeds").toList(),
            (QVariantList{QVariantMap{{"atMs", 0}, {"endMs", 1000}, {"percent", -100}}}));
  session().undo();

  session().retime({{"mode", "freeze"}, {"at_ms", 400}, {"hold_ms", 1000}});
  EXPECT_EQ(item().time_sign, "activity");
  EXPECT_EQ(places(1), (Places{{0, 2000}}));
  EXPECT_EQ(selected("direction"), "mixed");
  EXPECT_TRUE(selected("changing").toBool());
  EXPECT_EQ(selected("speeds").toList().size(), 3);
  session().undo();

  session().retime({{"mode", "fit"}, {"duration_ms", 685}});  // 146 %
  EXPECT_EQ(item().time_sign, "");
  EXPECT_TRUE(item().detail.startsWith("146 % · ")) << item().detail.toStdString();
  EXPECT_EQ(selected("speedPercent"), 146);
  session().retime({{"mode", "normal"}});
  EXPECT_EQ(places(1), (Places{{0, 1000}}));
  EXPECT_EQ(said, QStringList());
}

TEST_F(Editor, TrimsAboveTheMainTrackAlone) {
  session().addToTimeline(footage);
  drag(100, y(1), 140, 5);  // onto a new track
  session().addToTimeline(footage);
  const Places main = places(2);
  session().select(rows()[1].items->rows()[0].id);
  session().playback()->seek(3000);
  session().trimToPlayhead(true);
  EXPECT_EQ(places(1), (Places{{3000, kLength - 2000}}));
  EXPECT_EQ(places(2), main);
}

TEST_F(Editor, ReplacesAndJoins) {
  session().addToTimeline(footage);
  session().playback()->seek(2000);
  session().split();
  EXPECT_EQ(session().can()["join"], true);
  session().joinItems();
  EXPECT_EQ(places(1), (Places{{0, kLength}}));
  EXPECT_EQ(session().can()["join"], false);
  session().select(rows()[1].items->rows()[0].id);
  session().replaceClip(sound);
  EXPECT_FALSE(said.isEmpty());  // no picture for a video track
  EXPECT_EQ(session().history()->rowCount(), 3);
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
  session().changeTransition({{"type", "dissolve"}, {"duration_ms", 600}});
  EXPECT_EQ(session().selection()["transition"], "dissolve");
  EXPECT_EQ(session().selection()["transitionMs"], 600);
  EXPECT_EQ(rows()[1].items->rows()[0].transition_ms, 0);
  EXPECT_EQ(rows()[1].items->rows()[1].transition_ms, 600);
  session().changeTransition({{"type", "none"}, {"duration_ms", 600}});
  EXPECT_EQ(session().selection()["transition"], "none");
}

TEST_F(Editor, ChangesTheSettingsOfATransition) {
  session().addToTimeline(footage);
  session().addToTimeline(footage);
  session().select(rows()[1].items->rows()[1].id);
  session().changeTransition({{"type", "wipe"}, {"duration_ms", 600}});
  EXPECT_EQ(session().selection()["transitionAngle"], 0);
  EXPECT_EQ(session().selection()["transitionEasing"], "linear");
  session().changeTransition(
      {{"type", "wipe"}, {"duration_ms", 400}, {"angle_degrees", 45.0}, {"easing", "ease_in"}});
  EXPECT_EQ(session().selection()["transitionMs"], 400);
  EXPECT_EQ(session().selection()["transitionAngle"], 45);
  EXPECT_EQ(session().selection()["transitionEasing"], "ease_in");
  // What is left out gets its usual value again.
  session().changeTransition({{"type", "dip_to_color"}, {"duration_ms", 400}});
  EXPECT_EQ(session().selection()["transitionColor"], "#000000");
  session().changeTransition(
      {{"type", "dip_to_color"}, {"duration_ms", 400}, {"color", "#102030"}});
  EXPECT_EQ(session().selection()["transitionColor"], "#102030");
  EXPECT_EQ(session().transition_kinds().size(), 21);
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

TEST_F(Editor, ChangesTheSoundOfClipsAndOfTheWholeVideo) {
  session().addToTimeline(footage);
  session().select(rows()[1].items->rows()[0].id);
  EXPECT_EQ(session().selection()["hasSound"], true);
  EXPECT_EQ(session().sound_effect_kinds().size(), 14);
  session().changeSoundEffects(
      {QVariantMap{{"type", "compress"}, {"amount_percent", 60}}, QVariantMap{{"type", "echo"}}});
  session().changeSoundEffects({QVariantMap{{"type", "echo"}}}, "remove");
  const QVariantList effects = session().selection()["soundEffects"].toList();
  ASSERT_EQ(effects.size(), 1);
  EXPECT_EQ(effects[0].toMap()["settings"].toList()[0].toMap()["value"], 60);
  session().changeSoundEffects({});
  session().changeClip({{"pan_percent", -30}, {"channels", "mono"}});
  EXPECT_EQ(session().selection()["panPercent"], -30);
  EXPECT_EQ(session().selection()["channels"], "mono");
  session().changeClip({{"pan_percent", 0}, {"channels", "stereo"}});

  // What isn't measured can't be made equally loud.
  EXPECT_EQ(session().loudness()["known"], false);
  said.clear();
  session().matchLoudness();
  ASSERT_EQ(said.size(), 1);
  EXPECT_TRUE(said[0].contains("isn't measured")) << said[0].toStdString();
  editor::FootageLayers layers;
  layers.loudness = editor::Layer<editor::LoudnessData>{
      .status = editor::LayerStatus::ready,
      .data = editor::LoudnessData{-200, std::vector<int>(75, -200)}};
  session().library()->put_footage(footage.toStdString(), layers);
  EXPECT_EQ(session().loudness()["lufs"], -20.0);
  session().matchLoudness();
  EXPECT_EQ(session().selection()["volumePercent"], 158);  // to -16: 10^(4/20)
  EXPECT_EQ(session().loudness()["lufs"], -16.0);
  session().setLoudness(-14);
  EXPECT_EQ(editor::master_volume_percent(session().document()), 126);  // 10^(2/20)
  session().undo();
  session().undo();
  EXPECT_EQ(session().loudness()["lufs"], -20.0);

  const QString main = rows()[1].id;
  session().changeTrack(main, {{"volume_percent", 80}, {"pan_percent", 10}, {"duck_percent", 70}});
  EXPECT_EQ(rows()[1].volume_percent, 80);
  EXPECT_EQ(rows()[1].pan_percent, 10);
  EXPECT_EQ(rows()[1].duck_percent, 70);
}

/// A face in the middle for the first 5 s of a file.
editor::FootageLayers with_face() {
  editor::Face face{.id = 1};
  for (int at = 0; at <= 5000; at += 200) {
    face.boxes.push_back({.at_ms = at, .x = 300, .y = 500, .width = 100, .height = 200});
  }
  editor::FootageLayers layers;
  layers.faces = editor::Layer<editor::FacesData>{.status = editor::LayerStatus::ready,
                                                  .data = editor::FacesData{.faces = {face}}};
  return layers;
}

TEST_F(Editor, BlursAndFollowsFaces) {
  session().addToTimeline(footage);
  ASSERT_TRUE(wait([&] { return !app.indexer()->busy(); }));
  session().library()->put_footage(footage.toStdString(), {});
  said.clear();
  session().blurFaces();
  ASSERT_EQ(said.size(), 1);
  EXPECT_TRUE(said[0].contains("not searched for faces yet")) << said[0].toStdString();
  app.settings()->set_find_faces(false);
  session().blurFaces();
  EXPECT_TRUE(said.last().contains("turned off in the settings")) << said.last().toStdString();

  session().library()->put_footage(footage.toStdString(), with_face());
  const int steps = session().history()->rowCount();
  session().blurFaces();
  EXPECT_TRUE(said.last().contains("please check")) << said.last().toStdString();
  EXPECT_EQ(session().selection()["blurredFaces"], true);
  EXPECT_EQ(session().history()->rowCount(), steps + 1);
  session().changeEffects({QVariantMap{{"type", "blur"}}}, "remove");  // must not uncover a face
  EXPECT_EQ(session().selection()["blurredFaces"], true);
  session().showFaces();
  EXPECT_EQ(session().selection()["blurredFaces"], false);
  session().undo();
  EXPECT_EQ(session().selection()["blurredFaces"], true);

  session().resize(720, 1280);
  session().followFace();
  EXPECT_EQ(session().selection()["xPercent"], 63);  // 0.2 * 316
  app.settings()->set_find_faces(true);
}

TEST_F(Editor, SaysOnTheClipThatFacesAreToBeBlurredAgain) {
  session().addToTimeline(footage);
  ASSERT_TRUE(wait([&] { return !app.indexer()->busy(); }));
  session().library()->put_footage(footage.toStdString(), with_face());
  session().blurFaces();
  const auto unsearched = [&] { return rows().back().items->rows()[0].unsearched; };
  EXPECT_FALSE(unsearched());
  editor::ProjectDocument changed = session().document();
  editor::Clip& clip = editor::clips_of(editor::main_track(changed))->front();
  std::vector<editor::Effect> effects = editor::effects_of(clip);
  editor::Mask mask = *effects.at(0).mask.value();
  mask.searched = std::optional(editor::SearchedRange{.start_ms = 0, .end_ms = 5000});
  effects[0].mask = std::optional(mask);
  clip.effects = std::optional(effects);
  session().show_proposal(changed);  // it goes on to 7.5 s
  EXPECT_TRUE(unsearched());
}

/// What a file's badge says while faces aren't looked for.
TEST_F(Editor, NobodyWaitsForFacesThatAreSwitchedOff) {
  ASSERT_TRUE(wait([&] { return !app.indexer()->busy(); }));
  const auto row = [&] { return session().library()->media()->rows()[0]; };
  EXPECT_TRUE(row().index_detail.contains("Faces: ready")) << row().index_detail.toStdString();
  // Everything else is there.
  editor::FootageLayers layers = session().project().footage(footage.toStdString());
  layers.transcript = {.status = editor::LayerStatus::skipped};
  layers.captions = {.status = editor::LayerStatus::skipped};
  layers.faces.reset();
  app.settings()->set_find_faces(false);
  session().library()->put_footage(footage.toStdString(), layers);
  EXPECT_EQ(row().index_label, "Indexed");
  EXPECT_FALSE(app.indexer()->wants(footage.toStdString()));
  app.settings()->set_find_faces(true);
  EXPECT_TRUE(wait([&] { return row().index_detail.contains("Faces: ready"); }));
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

/// Gives the clip a word every half second, and waits until nothing is indexed any more.
void speak(EditorSession& session, const AppController& app, const QString& asset) {
  ASSERT_TRUE(wait([&] { return !app.indexer()->busy(); }));
  editor::TranscriptData transcript{"en", {{0, 7000, "x", {}}}};
  for (int at = 0; at < 7000; at += 500) {
    transcript.sentences[0].words.push_back({at, at + 400, " word"});
  }
  session.library()->put_footage(
      asset.toStdString(),
      {.transcript = {.status = editor::LayerStatus::ready, .data = transcript}});
}

TEST_F(Editor, MakesCaptionsInOneStep) {
  session().addToTimeline(footage);
  ASSERT_TRUE(wait([&] { return !app.indexer()->busy(); }));
  EXPECT_EQ(session().can()["captions"], false);
  EXPECT_FALSE(session().captions()["why"].toString().isEmpty());
  speak(session(), app, footage);
  EXPECT_EQ(session().can()["captions"], true);
  EXPECT_EQ(session().captions()["look"], "plain");
  EXPECT_EQ(session().captions()["words"], 4);
  const int steps = session().history()->rowCount();
  const QString main = session().captions()["tracks"].toList()[0].toMap()["value"].toString();
  session().makeCaptions(main, 2, "highlight");
  EXPECT_EQ(session().history()->rowCount(), steps + 1);
  EXPECT_EQ(rows()[0].items->rowCount(), 7);
  EXPECT_EQ(session().captions()["exist"], true);

  // A title doesn't go onto the captions. Without another track it gets one, in the same step.
  session().addText();
  EXPECT_EQ(rows()[0].items->rowCount(), 7);
  EXPECT_EQ(rows()[1].items->rowCount(), 1);
  session().undo();
  session().deleteTrack(rows()[1].id);
  session().addText();
  EXPECT_EQ(rows()[0].items->rowCount(), 1);
  EXPECT_EQ(rows()[1].items->rowCount(), 7);
  EXPECT_EQ(session().history()->rowCount(), steps + 3);

  // One caption changed, then all like it.
  session().select(rows()[1].items->rows()[2].id);
  EXPECT_EQ(session().selection()["caption"], true);
  EXPECT_EQ(session().selection()["highlightColor"], "#FFD60A");
  session().changeText({{"style", QVariantMap{{"highlight_color", "none"}, {"font", "impact"}}}});
  session().styleTrackLikeThis();
  session().select(rows()[1].items->rows()[5].id);
  EXPECT_EQ(session().selection()["font"], "impact");
  EXPECT_EQ(session().selection()["highlightColor"], "");
  session().undo();
  EXPECT_EQ(session().selection()["font"], "avenir_next");
}

TEST_F(Editor, ChangesTheLookOfSeveralTexts) {
  for (const int at : {0, 4000}) {
    session().playback()->seek(at);
    session().addText();
  }
  const QString first = rows()[0].items->rows()[0].id;
  const QString second = rows()[0].items->rows()[1].id;
  const auto of = [&](const QString& id, const char* name) {
    session().select(id);
    return session().selection()[name];
  };
  session().select(first);
  session().toggleSelected(second);
  const int steps = session().history()->rowCount();
  session().changeText({{"style", QVariantMap{{"outline_percent", 12}}}});
  EXPECT_EQ(session().history()->rowCount(), steps + 1);
  EXPECT_EQ(of(first, "outlinePercent"), 12);
  EXPECT_EQ(of(second, "outlinePercent"), 12);

  // ⌥⌘V takes away what the copied text doesn't have.
  session().changeText({{"style", QVariantMap{{"highlight_color", "#FF0000"}}}});
  session().select(first);
  session().copy();
  session().select(second);
  EXPECT_EQ(session().can()["pasteProperties"], true);
  session().pasteProperties();
  EXPECT_EQ(of(second, "highlightColor"), "");

  session().changeText({{"text", "one two"}});
  session().playback()->seek(5000);
  session().split();
  EXPECT_EQ(rows()[0].items->rowCount(), 3);
  EXPECT_EQ(session().selection()["text"], "two");
  session().joinItems();
  EXPECT_EQ(rows()[0].items->rowCount(), 2);
}

// --- shapes (plan 24 §4.8) ---

TEST_F(Editor, AddsShapes) {
  session().addToTimeline(footage);
  session().playback()->seek(2000);
  session().addShape("star");
  EXPECT_EQ(places(0), (Places{{2000, 3000}}));
  EXPECT_EQ(rows()[0].items->rows()[0].kind, "shape");
  EXPECT_EQ(rows()[0].items->rows()[0].label, "Star");
  EXPECT_EQ(session().selection()["shape"], "star");
  EXPECT_EQ(session().selection()["shapes"], 1);

  session().addShape("background");
  ASSERT_EQ(rows().size(), 3);
  EXPECT_EQ(places(2), (Places{{0, kLength}}));
  EXPECT_EQ(session().selection()["heightPercent"], 100.0);
  EXPECT_EQ(session().selected_ids(), QStringList{rows()[2].items->rows()[0].id});

  // 16:9 in 2.39:1: 12.81 percent at the top and at the bottom.
  session().addShape("bars");
  EXPECT_EQ(places(0), (Places{{0, kLength}, {0, kLength}, {2000, 3000}}));
  EXPECT_EQ(session().selection()["shapes"], 2);
  EXPECT_EQ(session().selection()["heightPercent"], 12.81);
  EXPECT_EQ(session().selection()["yPercent"], 43.6);
  EXPECT_EQ(session().selection()["widthPercent"], 100.0);
  EXPECT_EQ(session().selection()["color"], "#000000");
  session().undo();  // both at once
  EXPECT_EQ(places(0), (Places{{2000, 3000}}));
}

TEST_F(Editor, MakesBarsForAnyCanvas) {
  const auto bars = [&](const char* name, int width, int height) {
    timeline.set_session(nullptr);
    app.closeProject();
    EXPECT_TRUE(app.create(url(folder / name), width, height, 30));
    listen();
    session().addShape("bars");
    const QVariantMap shape = session().selection();
    return std::vector{shape["xPercent"].toDouble(), shape["yPercent"].toDouble(),
                       shape["widthPercent"].toDouble(), shape["heightPercent"].toDouble(),
                       shape["durationMs"].toDouble()};
  };
  // 3:1: (100 - 100 * 2.39 / 3) / 2 = 10.17 at the left and right.
  EXPECT_EQ(bars("Wide", 1500, 500), (std::vector{44.92, 0.0, 10.17, 100.0, 5000.0}));
  EXPECT_TRUE(said.isEmpty());
  bars("Cinema", 2390, 1000);
  EXPECT_EQ(said, QStringList{"This picture already has the shape of cinema."});
  EXPECT_FALSE(session().can_undo());
}

TEST_F(Editor, MakesAnOverlayTrackAboveTheVideo) {
  session().addToTimeline(footage);
  session().moveTrack(rows()[0].id, false);  // the only overlay track goes below
  ASSERT_TRUE(rows()[0].is_main);
  session().addShape("arrow");
  EXPECT_EQ(rows().size(), 3);
  EXPECT_EQ(rows()[0].kind, "overlay");
  session().undo();
  session().addText();
  EXPECT_EQ(rows().size(), 3);
  EXPECT_EQ(session().selection()["kind"], "text");
  EXPECT_TRUE(said.isEmpty());
}

TEST_F(Editor, ChangesShapesWithTheInspector) {
  session().addShape("rectangle");
  const QString first = session().selected_id();
  session().addShape("star");
  session().toggleSelected(first);
  // Like QML, where every number is a double.
  session().changeShape({{"timeline_start_ms", 1000.0},
                         {"shape", "arrow"},
                         {"style", QVariantMap{{"height_percent", 1.5}, {"width_percent", 40.0}}}});
  EXPECT_EQ(places(0), (Places{{0, 3000}, {1000, 3000}}));
  EXPECT_EQ(session().history()->rowCount(), 3);  // one step
  EXPECT_EQ(session().selection()["shape"], "arrow");
  EXPECT_EQ(session().selection()["heightPercent"], 1.5);
  session().toggleSelected(first);
  EXPECT_EQ(session().selection()["shape"], "star");
  EXPECT_EQ(session().selection()["heightPercent"], 1.5);
  EXPECT_EQ(session().selection()["widthPercent"], 40.0);

  session().split();
  EXPECT_EQ(said, QStringList{"A shape can't be split."});

  session().setKeyframe("x_percent", 0);
  session().playback()->seek(2000);
  session().setKeyframe("x_percent", 50);
  EXPECT_EQ(session().selection()["animated"], QStringList("x_percent"));
  session().playback()->seek(1000);
  EXPECT_EQ(session().selection()["xPercent"], 25.0);
  session().removeAnimation("x_percent");
  EXPECT_EQ(session().selection()["animated"], QStringList());

  session().duplicate();
  EXPECT_EQ(places(0), (Places{{0, 3000}, {1000, 3000}, {3000, 3000}}));
}

TEST_F(Editor, ASecondClickReachesTheShapeBelow) {
  session().addToTimeline(footage);
  session().addShape("bars");
  const QString lower = rows()[0].items->rows()[0].id;
  const QString upper = rows()[0].items->rows()[1].id;
  const auto click = [&] {
    timeline.press(100, y(0));
    timeline.release();
    return session().selected_id();
  };
  session().select("");
  EXPECT_EQ(click(), upper);
  EXPECT_EQ(click(), lower);
  EXPECT_EQ(click(), upper);
  EXPECT_EQ(click(), lower);
  drag(100, y(0), 140, y(0));
  EXPECT_EQ(session().selected_id(), lower);
  for (const ItemRow& item : rows()[0].items->rows()) {
    EXPECT_EQ(item.start_ms, item.id == lower ? 1000 : 0);
  }
  // Clips touch but never lie over each other: a click on the selected one changes nothing.
  for (int i = 0; i < 2; ++i) {
    timeline.press(100, y(1));
    timeline.release();
    EXPECT_EQ(session().selection()["kind"], "clip");
  }
}

}  // namespace
