// Snapping and drags: the cases in cases/timeline/, and what the desktop
// app adds: the preview is the real edit, and refusals in plain words.
#include <gtest/gtest.h>

#include <nlohmann/json.hpp>
#include <string>

#include "document/notation.hpp"
#include "document/transitions.hpp"
#include "operations/describe.hpp"
#include "support.hpp"
#include "timeline/drag.hpp"
#include "timeline/layout.hpp"
#include "timeline/quick_edits.hpp"

namespace {

using editor::DragKind;
using editor::DragResult;
using editor::Ms;
using editor::OnNewTrack;
using editor::OnTrack;
using editor::SnapContext;
using nlohmann::json;

json shared_cases(const std::string& name) {
  return read_json(std::filesystem::path(TIMELINE_CASES_DIR) / "geometry.json").at(name);
}

SnapContext snapping(std::vector<Ms> targets = {}) {
  return {.fps = 60, .px_per_second = 100, .targets = std::move(targets)};
}

DragKind kind_of(const json& row) {
  return rfl::string_to_enum<DragKind>(row.at("kind").get<std::string>()).value();
}

json operations_of(const DragResult& result) {
  json operations = json::array();
  for (const auto& operation : result.operations) {
    operations.push_back({{"op", operation.op}, {"params", to_json(operation.params)}});
  }
  return operations;
}

TEST(Snapping, MatchesTheWebApp) {
  for (const json& row : shared_cases("tick_step")) {
    EXPECT_EQ(editor::tick_step(row.at("px_per_second")), row.at("step_ms"));
  }
  // Further out than the web app goes: two hours and a day in a window of 1,000 px.
  EXPECT_EQ(editor::tick_step(0.139), 600'000);
  EXPECT_EQ(editor::tick_step(0.0116), 3'600'000);
  for (const json& row : shared_cases("scrub_time")) {
    EXPECT_EQ(
        editor::scrub_time(row.at("raw_ms"), row.at("duration_ms"), snapping(row.at("targets"))),
        row.at("expected"))
        << row.at("name");
  }
  for (const json& row : shared_cases("snap_block")) {
    EXPECT_EQ(
        editor::snap_block(row.at("start_ms"), row.at("duration_ms"), snapping(row.at("targets"))),
        row.at("expected"))
        << row.at("name");
  }
}

TEST(ClipDrag, MatchesTheWebApp) {
  for (const json& row : shared_cases("clip_drag")) {
    SCOPED_TRACE(row.at("name").get<std::string>());
    json clips = json::array();
    json assets;
    for (json clip : row.at("clips")) {
      const std::string asset = "asset-" + clip.at("id").get<std::string>();
      assets[asset] = {{"duration_ms", clip.at("asset_duration_ms")},
                       {"width", 1920},
                       {"height", 1080},
                       {"fps_num", 30},
                       {"fps_den", 1},
                       {"has_audio", true}};
      clip.erase("asset_duration_ms");
      clip["asset_id"] = asset;
      clips.push_back(clip);
    }
    const auto document = parse(
        {{"settings", json::object()},
         {"tracks", {{{"kind", "video"}, {"id", "main"}, {"name", "Main"}, {"clips", clips}}}}});
    const auto context = make_context(assets);
    const DragResult result =
        editor::clip_drag(document, context, row.at("id"), kind_of(row), row.at("delta_ms"),
                          row.at("ripple"), OnTrack{"main"}, snapping());
    EXPECT_EQ(operations_of(result), row.at("operations"));
    ASSERT_TRUE(result.preview);
    EXPECT_EQ(
        editor::write_document(*result.preview),
        editor::write_document(editor::apply_group(document, result.operations, context).document));
  }
}

/// A clip that shows a whole file of 10 s, at 6000 ms.
editor::ProjectDocument with_speed(int percent, int length) {
  return parse({{"settings", json::object()},
                {"tracks",
                 {{{"kind", "video"},
                   {"id", "main"},
                   {"name", "Main"},
                   {"clips",
                    {{{"id", "c1"},
                      {"asset_id", "a"},
                      {"timeline_start_ms", 6000},
                      {"source_in_ms", 0},
                      {"source_out_ms", 10'000},
                      {"retime", {{"speed_percent", percent}, {"duration_ms", length}}}}}}}}}});
}

/// The clip after a drag, as notation, or "" if the drag does nothing.
std::string dragged(const editor::ProjectDocument& document, DragKind kind, editor::Ms delta,
                    bool ripple = false) {
  const auto context = make_context(json{{"a",
                                          {{"duration_ms", 10'000},
                                           {"width", 1920},
                                           {"height", 1080},
                                           {"fps_num", 30},
                                           {"fps_den", 1},
                                           {"has_audio", true}}}});
  const DragResult result =
      editor::clip_drag(document, context, "c1", kind, delta, ripple, OnTrack{"main"}, snapping());
  EXPECT_FALSE(result.rejection) << *result.rejection;
  return result.operations.empty() ? "" : editor::format_track(result.preview->tracks[0]);
}

TEST(ClipDrag, KeepsTheSpeed) {
  const auto slow = with_speed(50, 20'000);
  EXPECT_EQ(dragged(slow, DragKind::trim_end, -4000), "[gap 0s-6s] [c1 6s-22s a@0s 50%]");
  EXPECT_EQ(dragged(slow, DragKind::trim_start, 4000), "[gap 0s-10s] [c1 10s-26s a@2s 50%]");
  EXPECT_EQ(dragged(slow, DragKind::trim_start, 4000, true), "[gap 0s-6s] [c1 6s-22s a@2s 50%]");
  const auto fast = with_speed(300, 3333);
  EXPECT_EQ(dragged(fast, DragKind::trim_end, -1333), "[gap 0s-6s] [c1 6s-8s a@0s 300%]");
}

TEST(ClipDrag, StopsAtTheShortestLengthAndTheFile) {
  // One frame at 60 fps is 17 ms: at least 9 ms of the file at half speed, 51 at triple speed.
  const auto slow = with_speed(50, 20'000);
  EXPECT_EQ(dragged(slow, DragKind::trim_end, -90'000), "[gap 0s-6s] [c1 6s-6.018s a@0s 50%]");
  EXPECT_EQ(dragged(slow, DragKind::trim_start, 90'000),
            "[gap 0s-25.982s] [c1 25.982s-26s a@9.991s 50%]");
  EXPECT_EQ(dragged(slow, DragKind::trim_end, 5000), "");
  EXPECT_EQ(dragged(slow, DragKind::trim_start, -5000), "");
  EXPECT_EQ(dragged(with_speed(300, 3333), DragKind::trim_end, -90'000),
            "[gap 0s-6s] [c1 6s-6.017s a@0s 300%]");
}

TEST(ClipDrag, PullsTheEdgesOfAPictureOutWithoutEnd) {
  const auto drag = [](bool is_still, DragKind kind, editor::Ms delta) {
    const auto document = parse({{"settings", json::object()},
                                 {"tracks",
                                  {{{"kind", "video"},
                                    {"id", "main"},
                                    {"name", "Main"},
                                    {"clips",
                                     {{{"id", "c1"},
                                       {"asset_id", "a"},
                                       {"timeline_start_ms", 6000},
                                       {"source_in_ms", 1000},
                                       {"source_out_ms", 5000}}}}}}}});
    const auto context = make_context(json{{"a",
                                            {{"duration_ms", 5000},
                                             {"width", 1920},
                                             {"height", 1080},
                                             {"fps_num", 1},
                                             {"fps_den", 1},
                                             {"has_audio", false},
                                             {"is_still", is_still}}}});
    const DragResult result =
        editor::clip_drag(document, context, "c1", kind, delta, false, OnTrack{"main"}, snapping());
    return result.preview ? editor::format_track(result.preview->tracks[0]) : *result.rejection;
  };
  EXPECT_EQ(drag(true, DragKind::trim_start, -3000), "[gap 0s-3s] [c1 3s-10s a@-2s]");
  EXPECT_EQ(drag(false, DragKind::trim_start, -3000), "[gap 0s-5s] [c1 5s-10s a@0s]");
  EXPECT_EQ(drag(true, DragKind::trim_end, 60'000), "[gap 0s-6s] [c1 6s-70s a@1s]");
  EXPECT_EQ(drag(false, DragKind::trim_end, 60'000), "[gap 0s-6s] [c1 6s-10s a@1s]");
}

TEST(ClipDrag, KeepsTheTransitionsOnBothSides) {
  const auto clip = [](const char* id, int start) -> json {
    return {{"id", id},
            {"asset_id", "a"},
            {"timeline_start_ms", start},
            {"source_in_ms", 2000},
            {"source_out_ms", 6000},
            {"transition_in", {{"type", "dissolve"}, {"duration_ms", 400}}}};
  };
  json first = clip("c0", 0);
  first.erase("transition_in");
  const auto document = parse({{"settings", json::object()},
                               {"tracks",
                                {{{"kind", "video"},
                                  {"id", "main"},
                                  {"name", "Main"},
                                  {"clips", {first, clip("c1", 4000), clip("c2", 8000)}}}}}});
  const auto context = make_context(json{{"a",
                                          {{"duration_ms", 10'000},
                                           {"width", 1920},
                                           {"height", 1080},
                                           {"fps_num", 30},
                                           {"fps_den", 1},
                                           {"has_audio", true}}}});
  // Away from the clip before it, and back.
  const auto away = editor::clip_drag(document, context, "c1", DragKind::trim_start, 1000, false,
                                      OnTrack{"main"}, snapping());
  ASSERT_TRUE(away.preview);
  EXPECT_EQ(editor::format_track(away.preview->tracks[0]),
            "[c0 0s-4s a@2s] [gap 4s-5s] [c1 5s-8s a@3s] [c2 8s-12s a@2s]");
  const auto back = editor::clip_drag(*away.preview, context, "c1", DragKind::trim_start, -1000,
                                      false, OnTrack{"main"}, snapping());
  ASSERT_TRUE(back.preview);
  const auto active = [](const editor::ProjectDocument& shown, std::size_t i) {
    return editor::active_transition(*editor::clips_of(shown.tracks[0]), i, 17).has_value();
  };
  EXPECT_FALSE(active(*away.preview, 1));
  EXPECT_TRUE(active(*away.preview, 2));
  EXPECT_TRUE(active(*back.preview, 1));
  EXPECT_TRUE(active(*back.preview, 2));
}

TEST(ClipDrag, ChangesNothingWhereTheEdgeWas) {
  // 3333 ms at 300 % would be 9999 ms of the file, one less than there is.
  for (const auto& document : {with_speed(300, 3333), with_speed(50, 20'000)}) {
    for (const DragKind kind : {DragKind::trim_start, DragKind::trim_end}) {
      EXPECT_EQ(dragged(document, kind, 0), "");
      EXPECT_EQ(dragged(document, kind, 0, true), "");
    }
  }
}

TEST(TextDrag, MatchesTheWebApp) {
  for (const json& row : shared_cases("text_drag")) {
    SCOPED_TRACE(row.at("name").get<std::string>());
    const auto document = parse({{"settings", json::object()},
                                 {"tracks",
                                  {{{"kind", "video"}, {"id", "main"}, {"name", "Main"}},
                                   {{"kind", "overlay"},
                                    {"id", "text"},
                                    {"name", "Text"},
                                    {"items",
                                     {{{"id", "t1"},
                                       {"text", "Intro"},
                                       {"timeline_start_ms", row.at("timeline_start_ms")},
                                       {"duration_ms", row.at("duration_ms")},
                                       {"style", json::object()}}}}}}}});
    json params = row.at("params");
    params["text_id"] = "t1";
    EXPECT_EQ(
        operations_of(editor::text_drag(document, make_context(json::object()), "t1", kind_of(row),
                                        row.at("delta_ms"), OnTrack{"text"}, snapping())),
        json::array({{{"op", "update_text"}, {"params", params}}}));
  }
}

// --- several tracks ---

/// Main [c1 0-10 s], upper video track (empty), a locked one, audio (empty), text (empty).
editor::ProjectDocument tracks() {
  return parse(json::parse(R"({"settings": {}, "tracks": [
      {"kind": "video", "id": "main", "name": "Main", "clips": [
        {"id": "c1", "asset_id": "av", "timeline_start_ms": 0,
         "source_in_ms": 0, "source_out_ms": 10000}]},
      {"kind": "video", "id": "upper", "name": "Upper"},
      {"kind": "video", "id": "locked", "name": "Locked", "locked": true},
      {"kind": "audio", "id": "audio", "name": "Audio"},
      {"kind": "overlay", "id": "text", "name": "Text"}]})"));
}

editor::EditContext assets() {
  const json facts = {{"duration_ms", 10000}, {"width", 1920}, {"height", 1080},
                      {"fps_num", 30},        {"fps_den", 1},  {"has_audio", true}};
  json music = facts;
  music["has_video"] = false;
  json silent = facts;
  silent["has_audio"] = false;
  return make_context(json{{"av", facts}, {"music", music}, {"silent", silent}});
}

DragResult move_to(const editor::Destination& destination) {
  return editor::clip_drag(tracks(), assets(), "c1", DragKind::move, 1000, false, destination,
                           snapping());
}

DragResult drop(const std::string& asset, const editor::Destination& destination) {
  return editor::media_drop(tracks(), assets(), asset, 2000, destination, snapping());
}

TEST(Drag, MovesToAnotherTrackOrANewOne) {
  EXPECT_EQ(operations_of(move_to(OnTrack{"upper"}))[0]["params"]["track_id"], "upper");
  const DragResult result = move_to(OnNewTrack{"video"});
  EXPECT_EQ(operations_of(result)[0]["params"]["new_track"]["kind"], "video");
  EXPECT_EQ(result.preview->tracks.size(), tracks().tracks.size() + 1);
}

TEST(Drag, RefusesWhereAClipCantGo) {
  for (const editor::Destination& destination : std::vector<editor::Destination>{
           {}, OnTrack{"text"}, OnTrack{"audio"}, OnTrack{"locked"}, OnNewTrack{"audio"}}) {
    const DragResult result = move_to(destination);
    EXPECT_TRUE(result.rejection);
    EXPECT_FALSE(result.preview);
    EXPECT_TRUE(result.operations.empty());
  }
}

TEST(Drag, DropsMediaWithItsPreview) {
  const DragResult result = drop("av", OnTrack{"upper"});
  ASSERT_TRUE(result.preview);
  const auto& clips = *editor::clips_of(*editor::find_track(*result.preview, "upper"));
  ASSERT_EQ(clips.size(), 1);
  EXPECT_TRUE(clips[0].id.starts_with(editor::kPreviewId));
  EXPECT_EQ(clips[0].timeline_start_ms, 2000);
  EXPECT_FALSE(drop("music", OnNewTrack{"audio"}).rejection);
}

TEST(Drag, RefusesMediaThatDoesNotFit) {
  EXPECT_TRUE(drop("music", OnTrack{"main"}).rejection);
  EXPECT_TRUE(drop("silent", OnTrack{"audio"}).rejection);
  EXPECT_TRUE(drop("av", OnTrack{"text"}).rejection);
  EXPECT_TRUE(drop("av", OnTrack{"locked"}).rejection);
  EXPECT_TRUE(drop("av", {}).rejection);
}

TEST(Drag, SaysInPlainWordsWhyATrimIsRefused) {
  auto document = tracks();
  editor::clips_of(document.tracks[0])->front().source_out_ms = 5000;
  editor::clips_of(document.tracks[0])
      ->push_back({.id = "c2", .asset_id = "av", .timeline_start_ms = 5000, .source_out_ms = 5000});
  const DragResult result = editor::clip_drag(document, assets(), "c1", DragKind::trim_end, 1000,
                                              false, OnTrack{"main"}, snapping());
  EXPECT_EQ(result.rejection, "There is another clip in the way.");
}

// --- words for the user ---

TEST(Describe, WritesAndReadsTimes) {
  EXPECT_EQ(editor::format_time(62'005), "1:02.005");
  EXPECT_EQ(editor::format_short(12'000), "0:12");
  EXPECT_EQ(editor::format_short(12'500), "0:12.5");
  EXPECT_EQ(editor::format_short(600'000), "10:00");
  EXPECT_EQ(editor::parse_time("1:02.5"), 62'500);
  EXPECT_EQ(editor::parse_time(" 12.5s "), 12'500);
  EXPECT_EQ(editor::parse_time("1:75"), std::nullopt);
  EXPECT_EQ(editor::format_time(3'599'999), "59:59.999");
  EXPECT_EQ(editor::format_time(3'723'004), "1:02:03.004");
  EXPECT_EQ(editor::format_short(3'600'000), "1:00:00");
  EXPECT_EQ(editor::format_short(-7'200'500), "-2:00:00.5");
  EXPECT_EQ(editor::parse_time("1:02:03"), 3'723'000);
  EXPECT_EQ(editor::parse_time("90:00"), 5'400'000);
  EXPECT_EQ(editor::parse_time("1:60:00"), std::nullopt);
  EXPECT_EQ(editor::parse_time("soon"), std::nullopt);
}

TEST(Describe, SaysWhatAnOperationDid) {
  const auto describe = [](const std::string& op, const json& params) {
    return editor::describe_operation(op, generic(params));
  };
  EXPECT_EQ(describe("add_clip", {{"timeline_start_ms", nullptr}}), "Added a clip at the end");
  EXPECT_EQ(
      describe("move_clip", {{"timeline_start_ms", 1500}, {"new_track", {{"kind", "video"}}}}),
      "Moved a clip to 0:01.5 on a new video track");
  EXPECT_EQ(describe("trim_clip", {{"source_in_ms", 5000}, {"ripple", true}}),
            "Trimmed a clip (in 0:05), ripple");
  EXPECT_EQ(describe("trim_clip", {{"new_start_ms", 2000}, {"new_end_ms", 4000}}),
            "Trimmed a clip (from 0:02 to 0:04)");
  EXPECT_EQ(describe("retime_clip", {{"mode", "ramp"}}), "Changed the speed of a clip over time");
  EXPECT_EQ(describe("retime_clip", {{"mode", "reverse"}}), "Turned a clip around");
  EXPECT_EQ(describe("retime_clip", {{"mode", "freeze"}, {"at_ms", 4000}, {"hold_ms", 1500}}),
            "Froze a picture at 0:04 for 0:01.5");
  EXPECT_EQ(describe("retime_clip", {{"mode", "loop"}, {"times", 3}}), "Repeated a clip 3 times");
  EXPECT_EQ(describe("retime_clip", {{"mode", "fit"}, {"duration_ms", 2500}}),
            "Fitted a clip to 0:02.5");
  EXPECT_EQ(describe("remove_ranges", {{"ranges", {json::object()}}}), "Cut out 1 range");
  EXPECT_EQ(describe("set_clip_properties",
                     {{"clip_ids", {"a"}}, {"speed_percent", 50}, {"ripple", true}}),
            "Changed the speed of a clip to 50 %");
  EXPECT_EQ(
      describe("set_clip_properties",
               {{"clip_ids", {"a", "b", "c"}}, {"volume_percent", 70}, {"fade_out_ms", 3000}}),
      "Changed volume and fade out of 3 clips");
  EXPECT_EQ(describe("set_transition", {{"clip_ids", {"a", "b", "c"}}, {"type", "dissolve"}}),
            "Added a dissolve to 3 cuts");
  EXPECT_EQ(describe("set_transition", {{"clip_ids", {"a"}}, {"type", "none"}}),
            "Removed the transition of a clip");
  const auto effects = [&](const std::vector<std::string>& types, int clips, const char* mode) {
    json list = json::array();
    for (const std::string& type : types) list.push_back({{"type", type}});
    return describe("set_effects",
                    {{"clip_ids", json(clips, "a")}, {"effects", list}, {"mode", mode}});
  };
  EXPECT_EQ(describe("set_effects", {{"clip_ids", {"a"}}, {"effects", {{{"type", "blur"}}}}}),
            "Added blur to a clip");
  EXPECT_EQ(effects({"blur", "grain"}, 3, "add"), "Added blur and film grain to 3 clips");
  EXPECT_EQ(effects({"blur", "grain", "glow", "edges"}, 3, "add"), "Added 4 effects to 3 clips");
  EXPECT_EQ(effects({"blur"}, 1, "replace"), "Changed the effects of a clip");
  EXPECT_EQ(effects({}, 2, "replace"), "Removed all effects of 2 clips");
  EXPECT_EQ(effects({"blur"}, 1, "remove"), "Removed blur of a clip");
  EXPECT_EQ(editor::plain_message({"set_effects", "too_many_effects", ""}),
            "A clip can have at most 8 effects.");
  EXPECT_EQ(editor::plain_message({"set_effects", "setting_not_available", ""}),
            "This type doesn’t have that setting.");
  EXPECT_EQ(describe("set_sound_effects",
                     {{"clip_ids", {"a", "b"}}, {"effects", {{{"type", "reduce_noise"}}}}}),
            "Added reduce noise to 2 clips");
  EXPECT_EQ(describe("set_sound_effects",
                     {{"clip_ids", {"a"}}, {"effects", json::array()}, {"mode", "replace"}}),
            "Removed all sound effects of a clip");
  EXPECT_EQ(describe("set_master_volume", {{"volume_percent", 140}}),
            "Changed the volume of the video to 140 %");
  EXPECT_EQ(describe("update_track", {{"track_id", "m"}, {"duck_percent", 70}}),
            "Changed the sound of a track");
  EXPECT_EQ(editor::plain_message({"set_sound_effects", "no_sound", ""}),
            "This file has no sound.");
  EXPECT_EQ(describe("set_keyframes", {{"property", "scale_percent"},
                                       {"keyframes", {{{"at_ms", 0}, {"value", 100}}}}}),
            "Animated the scale of an item");
  EXPECT_EQ(describe("add_shape", {{"shape", "arrow"}, {"timeline_start_ms", 1500}}),
            "Added an arrow at 0:01.5");
  EXPECT_EQ(describe("add_shape",
                     {{"shape", "rectangle"}, {"timeline_start_ms", 0}, {"new_track_below", true}}),
            "Added a background of a rectangle at 0:00");
  EXPECT_EQ(editor::plain_message({"update_shape", "shape_not_found", ""}), "The shape is gone.");
  EXPECT_EQ(describe("set_keyframes", {{"keyframes", json::array()}}), "Removed an animation");
}

TEST(Describe, SaysWhatAQuickEditDid) {
  const std::vector<std::tuple<std::string, json, std::string>> rows = {
      {"roll_slip_slide", {{"mode", "roll"}, {"by_ms", 500}}, "Moved a cut 0:00.5 later"},
      {"roll_slip_slide",
       {{"mode", "slip"}, {"by_ms", -2000}},
       "Slipped a clip to 0:02 earlier in its file"},
      {"roll_slip_slide",
       {{"mode", "slide"}, {"by_ms", 1000}},
       "Slid a clip 0:01 later between its neighbours"},
      {"copy_items", {{"item_ids", {"a"}}, {"to_ms", 4000}}, "Copied an item to 0:04"},
      {"copy_items", {{"item_ids", {"a", "b"}}, {"to_ms", 4000}}, "Copied 2 items to 0:04"},
      {"replace_clip", {{"clip_id", "a"}}, "Replaced the file of a clip"},
      {"close_gaps", {{"track_id", "t"}}, "Closed the gaps of a track"},
      {"join_clips", {{"clip_ids", {"a"}}}, "Joined a clip with what comes before"},
      {"copy_properties",
       {{"clip_ids", {"a", "b"}}, {"parts", {"look", "sound"}}},
       "Copied the look and sound of a clip to 2 clips"},
      {"add_clip",
       {{"timeline_start_ms", 1000}, {"overwrite", true}},
       "Added a clip at 0:01, overwriting"},
      {"add_captions", {{"captions", {json::object(), json::object()}}}, "Made captions: 2 texts"},
      {"set_text_style", {{"text_ids", {"a"}}}, "Changed the look of a text"},
      {"set_text_style", {{"track_id", "t"}}, "Changed the look of all texts on a track"},
      {"split_text", {{"at_ms", 2000}}, "Split a text at 0:02"},
      {"join_texts", {{"text_ids", {"a", "b"}}}, "Joined 2 texts"},
      {"replace_in_texts",
       {{"find", "Jon"}, {"replace", "John"}},
       "Replaced “Jon” with “John” in the texts"},
      {"replace_in_texts", {{"find", "um"}, {"replace", ""}}, "Removed “um” from the texts"},
      {"set_clip_properties",
       {{"clip_ids", {"a"}}, {"flip_x", true}},
       "Changed horizontal flip of a clip"},
      {"set_processing",
       {{"clip_ids", {"a", "b"}}, {"stabilise_percent", 50}, {"isolate_voice_percent", 100}},
       "Gave 2 clips stabilising and voice isolation"},
      {"set_processing",
       {{"clip_ids", {"a"}}, {"stabilise_percent", 0}, {"smooth_motion", true}},
       "Gave a clip smooth slow motion and took stabilising away"},
      {"set_processing",
       {{"clip_ids", {"a"}}, {"deinterlace", false}},
       "Took deinterlacing away from a clip"},
      {"set_keyframes",
       {{"property", "effect_amount"},
        {"effect", "blur"},
        {"keyframes", {{{"at_ms", 0}, {"value", 100}}}}},
       "Animated the blur of a clip"},
      {"set_mask", {{"clip_ids", {"a"}}, {"mask", json::object()}}, "Cropped a clip"},
      {"set_mask", {{"clip_ids", {"a", "b"}}, {"remove", true}}, "Removed the crop of 2 clips"},
      {"set_mask",
       {{"clip_ids", {"a"}}, {"effect", "blur"}, {"mask", json::object()}},
       "Limited the blur of a clip to a part of the picture"},
      {"set_mask",
       {{"clip_ids", {"a"}}, {"mask", json::parse(R"({"areas": [{"shape": "person"}]})")}},
       "Cut out the person in a clip"},
      {"set_mask",
       {{"clip_ids", {"a"}},
        {"mask", json::parse(R"({"areas": [{"shape": "person"}], "inverted": true})")}},
       "Took the person out of a clip"},
      {"set_mask",
       {{"clip_ids", {"a"}},
        {"effect", "blur"},
        {"mask", json::parse(R"({"areas": [{"shape": "person"}], "inverted": true})")}},
       "Limited the blur of a clip to the background"},
      {"set_mask",
       {{"clip_ids", {"a"}}, {"effect", "blur"}, {"remove", true}},
       "Let the blur cover the whole picture of a clip"},
  };
  for (const auto& [op, params, sentence] : rows) {
    EXPECT_EQ(editor::describe_operation(op, generic(params)), sentence);
  }
  for (const char* rule :
       {"no_neighbours", "cannot_join", "words_mismatch", "words_invalid", "cannot_split_text",
        "no_captions", "caption_track", "texts_between", "not_on_this_mac", "amount_is_animated",
        "effect_not_found", "effect_ambiguous", "mask_is_searched", "places_not_increasing",
        "mask_moves_when_stabilised"}) {
    const std::string message = editor::plain_message({"join_clips", rule, "the internal words"});
    EXPECT_FALSE(message.empty());
    EXPECT_EQ(message.find("internal"), std::string::npos) << rule;
  }
}

// --- commands ---

/// Three touching clips of 4 s on the main track, and X at 1-3 s on V2; 60 fps.
struct QuickEdits : testing::Test {
  static json clip(const char* id, int start, int source, int length) {
    return {{"id", id},
            {"asset_id", "a"},
            {"timeline_start_ms", start},
            {"source_in_ms", source},
            {"source_out_ms", source + length}};
  }
  editor::ProjectDocument document = parse(
      {{"settings", json::object()},
       {"tracks",
        {{{"kind", "video"},
          {"id", "main"},
          {"name", "Main"},
          {"clips",
           {clip("A", 0, 1000, 4000), clip("B", 4000, 2000, 4000), clip("C", 8000, 3000, 4000)}}},
         {{"kind", "video"},
          {"id", "v2"},
          {"name", "V2"},
          {"clips", {clip("X", 1000, 0, 2000)}}}}}});
  editor::EditContext context = make_context(json{{"a",
                                                   {{"duration_ms", 10'000},
                                                    {"width", 1920},
                                                    {"height", 1080},
                                                    {"fps_num", 30},
                                                    {"fps_den", 1},
                                                    {"has_audio", true}}}});

  editor::PlacedItem item(const char* id) { return *editor::find_item(document, id); }
  std::string apply(const editor::Requests& requests, const char* track) {
    EXPECT_FALSE(requests.empty());
    for (const auto& [op, params] : requests) {
      document = editor::apply_operation(document, op, params, context).document;
    }
    return editor::format_track(*editor::find_track(document, track));
  }
};

TEST_F(QuickEdits, TrimOnlyTheMainTrackWithRipple) {
  const std::string main = editor::format_track(document.tracks[0]);
  EXPECT_EQ(
      apply(editor::trim_to_playhead(document, context, item("X"), DragKind::trim_start, 2000),
            "v2"),
      "[gap 0s-2s] [X 2s-3s a@1s]");
  EXPECT_EQ(editor::format_track(document.tracks[0]), main);
  // Not inside the selected clip: the main track's.
  EXPECT_EQ(apply(editor::trim_to_playhead(document, context, item("X"), DragKind::trim_end, 7000),
                  "main"),
            "[A 0s-4s a@1s] [B 4s-7s a@2s] [C 7s-11s a@3s]");
  EXPECT_TRUE(editor::trim_to_playhead(document, context, std::nullopt, DragKind::trim_end, 60'000)
                  .empty());
}

TEST_F(QuickEdits, ExtendTheNearerEdge) {
  EXPECT_EQ(apply(editor::extend_to_playhead(document, context, item("X"), 5000), "v2"),
            "[gap 0s-1s] [X 1s-5s a@0s]");
  EXPECT_EQ(apply(editor::extend_to_playhead(document, context, item("X"), 2000), "v2"),
            "[gap 0s-2s] [X 2s-5s a@1s]");
}

TEST_F(QuickEdits, SplitWhatIsUnderThePlayheadAndNotLocked) {
  EXPECT_EQ(editor::split_all_tracks(document, 2000).size(), 2U);
  EXPECT_EQ(editor::split_all_tracks(document, 1010).size(), 1U);  // X would leave 10 ms
  EXPECT_TRUE(editor::split_all_tracks(document, 4000).empty());
  document.tracks[1].visit([](auto& track) { track.locked = editor::Locked(true); });
  EXPECT_EQ(editor::split_all_tracks(document, 2000).size(), 1U);
}

TEST_F(QuickEdits, RollTheNearestCut) {
  EXPECT_EQ(apply(editor::roll_to_playhead(document, item("A"), 7500), "main"),
            "[A 0s-4s a@1s] [B 4s-7.5s a@2s] [C 7.5s-12s a@2.5s]");
  EXPECT_TRUE(editor::roll_to_playhead(document, item("X"), 2000).empty());
}

TEST_F(QuickEdits, SlideExactlyHalfASecondInThirtySteps) {
  for (int i = 0; i < 30; ++i) apply(editor::slide_by_frames(document, item("B"), 1), "main");
  EXPECT_EQ(item("B").start(), 4500);
  for (int i = 0; i < 30; ++i) apply(editor::slide_by_frames(document, item("B"), -1), "main");
  EXPECT_EQ(item("B").start(), 4000);
}

TEST_F(QuickEdits, SlipByTheSpeedOfTheClip) {
  const auto by = [&](int frames) {
    return to_json(editor::slip_by_frames(document, item("B"), frames)[0].params)["by_ms"];
  };
  EXPECT_EQ(by(1), 17);
  EXPECT_EQ(by(-10), -167);
}

TEST_F(QuickEdits, DeleteFromTheEnd) {
  EXPECT_TRUE(editor::delete_items({item("C"), item("X")}, true).empty());
  EXPECT_EQ(editor::delete_items({item("C"), item("X")}, false).size(), 2U);
  EXPECT_EQ(apply(editor::delete_items({item("B"), item("C")}, true), "main"), "[A 0s-4s a@1s]");
}

TEST_F(QuickEdits, SelectWhatLiesBetween) {
  using Ids = std::vector<std::string>;
  EXPECT_EQ(editor::items_between(document, "A", "C"), (Ids{"A", "B", "C"}));
  EXPECT_EQ(editor::items_between(document, "C", "B"), (Ids{"B", "C"}));
  EXPECT_EQ(editor::items_between(document, "B", "B"), Ids{"B"});
  EXPECT_EQ(editor::items_between(document, "X", "B"), Ids{"B"});
}

TEST_F(QuickEdits, JoinOnlyWhatIsSelected) {
  const std::string whole = editor::format_track(document.tracks[0]);
  apply(editor::split_all_tracks(document, 6000), "main");
  const auto& clips = *editor::clips_of(document.tracks[0]);
  const std::vector halves = {item(clips[1].id.c_str()), item(clips[2].id.c_str())};
  EXPECT_EQ(apply(editor::join_items(document, halves), "main"), whole);
  EXPECT_TRUE(editor::join_items(document, {item("A"), item("C")}).empty());
}

/// Texts T1 "one two" 0-2 s and T2 "three" 2-3 s on one track, T3 on another.
struct TextEdits : QuickEdits {
  void SetUp() override {
    const auto text = [](const char* id, const char* words, int start, int length) {
      return json{{"kind", "text"},
                  {"id", id},
                  {"text", words},
                  {"timeline_start_ms", start},
                  {"duration_ms", length}};
    };
    json all = json::parse(editor::write_document(document));
    json first = text("T1", "one two", 0, 2000);
    first["style"] = {{"bold", true}, {"font_size", 90}};
    json second = text("T2", "three", 2000, 1000);
    second["style"] = {{"highlight_color", "#FFD60A"}, {"width_percent", 80}};
    all["tracks"].push_back(
        {{"kind", "overlay"}, {"id", "o1"}, {"name", "O1"}, {"items", {first, second}}});
    all["tracks"].push_back({{"kind", "overlay"},
                             {"id", "o2"},
                             {"name", "O2"},
                             {"items", {text("T3", "four", 0, 1000)}}});
    document = parse(all);
  }
};

TEST_F(TextEdits, SplitOnlyInsideATextAndJoinAgain) {
  EXPECT_TRUE(editor::split_text_at(item("T1"), 2000).empty());
  EXPECT_TRUE(editor::split_text_at(item("A"), 1000).empty());
  const std::string whole = editor::format_track(*editor::find_track(document, "o1"));
  EXPECT_EQ(apply(editor::split_text_at(item("T1"), 1000), "o1"),
            "[T1 0s-1s \"one\" bottom] [n1 1s-2s \"two\" bottom] [T2 2s-3s \"three\" bottom]");
  EXPECT_EQ(apply(editor::join_items(document, {item("n1")}), "o1"), whole);  // with the one before
  EXPECT_EQ(apply(editor::join_items(document, {item("T1"), item("T2")}), "o1"),
            "[T1 0s-3s \"one two three\" bottom]");
}

TEST_F(TextEdits, JoinOnlyTextsOfOneTrack) {
  EXPECT_TRUE(editor::join_items(document, {item("T1")}).empty());  // nothing before it
  EXPECT_TRUE(editor::join_items(document, {item("T1"), item("T3")}).empty());
  EXPECT_TRUE(editor::join_items(document, {item("A"), item("T1")}).empty());
  const std::vector<editor::PlacedItem> many(21, item("T1"));
  EXPECT_TRUE(editor::join_items(document, many).empty());
}

TEST_F(TextEdits, PasteTheWholeLook) {
  EXPECT_TRUE(editor::paste_properties(item("A"), {item("T1")}).empty());
  EXPECT_TRUE(editor::paste_properties(item("T1"), {item("A")}).empty());
  apply(editor::paste_properties(item("T1"), {item("T2"), item("A"), item("T3")}), "o1");
  const auto style = [&](const char* id) { return to_json(rfl::to_generic(item(id).text->style)); };
  EXPECT_EQ(style("T2"), style("T1"));  // nothing is left of its own, as the highlight
  EXPECT_EQ(style("T3"), style("T1"));
  const std::vector<std::string> ids(1200, "T1");
  EXPECT_EQ(editor::style_texts(ids, generic(json{{"bold", true}})).size(), 3U);
}

// --- shapes (plan 24 §4.8) ---

/// On O1, above the three clips: the bar over everything, the same bar once more, a star at 5-8 s
/// and the text at 5-8 s. On O2 nothing.
struct ShapeEdits : QuickEdits {
  static json shape(const char* id, const char* kind, int start, int length, json style = {}) {
    return {{"id", id},
            {"shape", kind},
            {"timeline_start_ms", start},
            {"duration_ms", length},
            {"style", style.is_null() ? json::object() : style}};
  }
  void SetUp() override {
    json all = json::parse(editor::write_document(document));
    json star = shape("star", "star", 5000, 3000, {{"color", "#FF0000"}, {"x_percent", 12.5}});
    star["animations"] = {
        {{"property", "opacity_percent"}, {"keyframes", {{{"at_ms", 0}, {"value", 0}}}}}};
    all["tracks"].push_back({{"kind", "overlay"},
                             {"id", "o1"},
                             {"name", "O1"},
                             {"items",
                              {{{"kind", "text"},
                                {"id", "text"},
                                {"text", "Hi"},
                                {"timeline_start_ms", 5000},
                                {"duration_ms", 3000}}}},
                             {"shapes",
                              {shape("bar1", "rectangle", 0, 60'000, {{"second_color", "#00FF00"}}),
                               shape("bar2", "rectangle", 0, 60'000), star}}});
    all["tracks"].push_back({{"kind", "overlay"}, {"id", "o2"}, {"name", "O2"}});
    document = parse(all);
  }
  /// The ids under the pointer on O1 at a time, at 100 pixels per second.
  std::string under(double seconds) const {
    std::string ids;
    const double y = editor::kZoneHeight + 1.5 * editor::kRowHeight;  // O2 is the first row
    for (const editor::Hit& hit : editor::hits_at(document, seconds * 100, y, 100)) {
      ids += (ids.empty() ? "" : " ") + hit.id;
    }
    return ids;
  }
  DragResult drag(const char* id, DragKind kind, Ms delta, const editor::Destination& to) {
    return editor::shape_drag(document, context, id, kind, delta, to, snapping());
  }
};

TEST_F(ShapeEdits, AClickMeansTheTextAndThenTheShortestShape) {
  for (const double seconds : {5.1, 6.5, 7.9}) EXPECT_EQ(under(seconds), "text star bar2 bar1");
  EXPECT_EQ(under(20), "bar2 bar1");
  EXPECT_EQ(under(61), "");
  const double y = editor::kZoneHeight + 1.5 * editor::kRowHeight;
  const auto edge = editor::hit_test(document, 59.98 * 100, y, 100);
  ASSERT_TRUE(edge);
  EXPECT_EQ(edge->kind, editor::ItemKind::shape);
  EXPECT_EQ(edge->drag, DragKind::trim_end);
  std::string drawn;
  for (const auto* shape : editor::shapes_back_to_front(document.tracks[2])) drawn += shape->id;
  EXPECT_EQ(drawn, "bar1bar2star");
}

TEST_F(ShapeEdits, AreDraggedAndTrimmed) {
  EXPECT_EQ(operations_of(drag("star", DragKind::move, 1000, OnTrack{"o2"})),
            json::parse(R"([{"op": "update_shape", "params":
              {"shape_id": "star", "track_id": "o2", "timeline_start_ms": 6000}}])"));
  EXPECT_EQ(operations_of(drag("star", DragKind::trim_start, 1000, {})),
            json::parse(R"([{"op": "update_shape", "params":
              {"shape_id": "star", "timeline_start_ms": 6000, "duration_ms": 2000}}])"));
  EXPECT_EQ(operations_of(drag("star", DragKind::trim_end, -5000, {})),
            json::parse(R"([{"op": "update_shape", "params":
              {"shape_id": "star", "duration_ms": 17}}])"));
  EXPECT_EQ(drag("star", DragKind::move, 1000, OnTrack{"main"}).rejection,
            "Shapes can only move to an overlay track.");
  EXPECT_EQ(drag("gone", DragKind::move, 0, {}).rejection, "The shape is gone.");
  const std::vector<Ms> targets = editor::snap_targets(document, std::nullopt, "bar1");
  EXPECT_NE(std::ranges::find(targets, 60'000), targets.end());  // the end of the other bar
}

TEST_F(ShapeEdits, TakePartInTheCommands) {
  using Ids = std::vector<std::string>;
  // Shapes and texts together, by start and then id.
  EXPECT_EQ(editor::items_between(document, "bar2", "text"), (Ids{"bar2", "star", "text"}));
  EXPECT_EQ(editor::items_between(document, "text", "bar1"), (Ids{"bar1", "bar2", "star", "text"}));
  EXPECT_EQ(editor::items_between(document, "star", "A"), Ids{"A"});
  const editor::PlacedItem star = item("star");
  EXPECT_EQ(star.start(), 5000);
  EXPECT_EQ(star.end(), 8000);
  // Where texts can't, shapes can't either.
  EXPECT_TRUE(editor::split_text_at(star, 6000).empty());
  EXPECT_TRUE(editor::extend_to_playhead(document, context, star, 9000).empty());
  EXPECT_TRUE(editor::roll_to_playhead(document, star, 7000).empty());
  EXPECT_TRUE(editor::slip_by_frames(document, star, 1).empty());
  EXPECT_TRUE(editor::slide_by_frames(document, star, 1).empty());
  EXPECT_TRUE(editor::join_items(document, {item("bar1"), item("bar2")}).empty());
  EXPECT_TRUE(editor::join_items(document, {star, item("text")}).empty());
  EXPECT_EQ(editor::split_all_tracks(document, 6000).size(), 1U);  // only the clip

  EXPECT_EQ(apply(editor::delete_items({star, item("bar1"), item("text"), item("A")}, false), "o1"),
            "[bar2 0s-60s rectangle]");
  EXPECT_FALSE(editor::find_item(document, "A"));
}

TEST_F(ShapeEdits, PasteTheWholeLook) {
  for (const char* other : {"A", "text"}) {
    EXPECT_TRUE(editor::paste_properties(item("bar1"), {item(other)}).empty());
    EXPECT_TRUE(editor::paste_properties(item(other), {item("bar1")}).empty());
  }
  // The opacity of the star is animated: neither given nor taken.
  const auto bare = editor::paste_properties(item("star"), {item("bar1"), item("A")});
  ASSERT_EQ(bare.size(), 1U);
  EXPECT_EQ(to_json(bare[0].params), json::parse(R"({"shape_id": "bar1", "style": {
    "x_percent": 12.5, "y_percent": 0.0, "width_percent": 30.0, "height_percent": 30.0,
    "rotation_degrees": 0, "color": "#FF0000", "second_color": "none", "gradient_degrees": 0,
    "corner_percent": 0, "outline_percent": 0.0, "outline_color": "#000000", "filled": true,
    "reveal": "none"}})"));
  apply(bare, "o1");
  const auto style = [&](const char* id) {
    return to_json(rfl::to_generic(item(id).shape->style));
  };
  EXPECT_EQ(style("bar1"), style("star"));  // the gradient is gone
  apply(editor::paste_properties(item("bar2"), {item("star")}), "o1");
  EXPECT_EQ(style("star"), style("bar2"));
  EXPECT_TRUE(item("star").shape->animations.value());
}

}  // namespace
