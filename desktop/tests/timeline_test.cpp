// Snapping and drags: the cases shared with the web app (cases/timeline/), and what the desktop
// app adds: the preview is the real edit, and refusals in plain words.
#include <gtest/gtest.h>

#include <nlohmann/json.hpp>
#include <string>

#include "operations/describe.hpp"
#include "support.hpp"
#include "timeline/drag.hpp"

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
  EXPECT_EQ(describe("remove_ranges", {{"ranges", {json::object()}}}), "Cut out 1 range");
}

}  // namespace
