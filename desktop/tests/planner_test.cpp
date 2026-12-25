// The planner against the web compositor's own cases (compositor/cases/), and solo.
#include <gtest/gtest.h>

#include <nlohmann/json.hpp>
#include <string>
#include <variant>

#include "planner/audio_plan.hpp"
#include "planner/scene.hpp"
#include "planner/text_layout.hpp"
#include "support.hpp"

namespace {

using nlohmann::json;

const std::filesystem::path kCases = COMPOSITOR_CASES_DIR;

/// The short form of the case files, with what the web's test fills in.
editor::ProjectDocument document_of(const json& row) {
  json document = {{"settings", {{"fps", row.at("fps")}}}, {"tracks", json::array()}};
  int number = 0;
  for (json track : row.at("tracks")) {
    track["id"] = "t" + std::to_string(number);
    track["name"] = "Track " + std::to_string(number++);
    document["tracks"].push_back(track);
  }
  return parse(document);
}

editor::Facts facts_of(const json& row) {
  editor::Facts facts;
  for (const auto& [id, given] : row.at("facts").items()) {
    facts[id] = {.rate = {given.value("rate_num", 30), given.value("rate_den", 1)},
                 .frame_count = given.value("frame_count", 300),
                 .width = given.value("width", 1920),
                 .height = given.value("height", 1080),
                 .has_video = given.value("has_video", true),
                 .has_audio = given.value("has_audio", true)};
  }
  return facts;
}

TEST(SceneAt, MatchesTheWebApp) {
  for (const json& row : read_json(kCases / "scene_at.json")) {
    const auto document = document_of(row);
    const auto facts = facts_of(row);
    for (const auto& [frame, expected] : row.at("frames").items()) {
      SCOPED_TRACE(row.at("id").get<std::string>() + ", frame " + frame);
      json layers = json::array();
      for (const editor::SceneLayer& layer : editor::scene_at(document, std::stoll(frame), facts)) {
        if (const auto* video = std::get_if<editor::VideoLayer>(&layer)) {
          layers.push_back({{"kind", "video"},
                            {"clipId", video->clip_id},
                            {"sourceFrame", video->source_frame}});
        } else {
          layers.push_back(
              {{"kind", "text"}, {"itemId", std::get<editor::TextLayer>(layer).item_id}});
        }
      }
      EXPECT_EQ(layers, expected);
    }
  }
}

TEST(AudioPlan, MatchesTheWebApp) {
  for (const json& row : read_json(kCases / "audio_plan.json")) {
    SCOPED_TRACE(row.at("id").get<std::string>());
    const editor::AudioPlan plan = editor::audio_plan(document_of(row), facts_of(row));
    json entries = json::array();
    for (const auto& entry : plan.entries) {
      entries.push_back({{"clipId", entry.clip_id},
                         {"startSample", entry.start_sample},
                         {"sourceStartSample", entry.source_start_sample},
                         {"lengthSamples", entry.length_samples}});
    }
    EXPECT_EQ(entries, row.at("entries"));
    EXPECT_EQ(plan.total_samples, row.at("totalSamples"));
  }
}

TEST(ContainRect, MatchesTheWebApp) {
  const json cases = read_json(kCases / "fit_text.json").at("contain_rect");
  for (const json& row : cases) {
    const json& e = row.at("expected");
    EXPECT_EQ(editor::contain_rect(row.at("width"), row.at("height"), row.at("canvas_width"),
                                   row.at("canvas_height")),
              (editor::Rect{e.at("x"), e.at("y"), e.at("width"), e.at("height")}))
        << row;
  }
}

TEST(TextLayout, MatchesTheWebApp) {
  const json cases = read_json(kCases / "fit_text.json").at("text_layout");
  for (const json& row : cases) {
    SCOPED_TRACE(row.at("name").get<std::string>());
    std::vector<editor::LineMetrics> lines;
    for (const json& line : row.at("lines")) {
      lines.push_back({line.at("text"), line.at("width"), line.at("ascent"), line.at("descent")});
    }
    editor::TextStyle style;
    style.position = editor::TextPosition(row.at("position").get<std::string>());
    style.background = editor::Background(row.at("background").get<bool>());
    const editor::TextBox box = editor::text_layout(lines, 75, style, 1920, 1080);
    json got = json::array();
    for (const auto& line : box.lines) {
      got.push_back({{"text", line.text}, {"x", line.x}, {"baseline", line.baseline}});
    }
    EXPECT_EQ(got, row.at("expected"));
    ASSERT_EQ(box.box.has_value(), !row.at("box").is_null());
    if (!box.box) continue;
    EXPECT_EQ((json{{"x", box.box->x},
                    {"y", box.box->y},
                    {"width", box.box->width},
                    {"height", box.box->height}}),
              row.at("box"));
  }
}

TEST(Facts, CountsAtLeastOneFrame) {
  const auto facts = editor::facts_of(
      {{.id = "a", .duration_ms = 1001, .fps_num = 30'000, .fps_den = 1001, .has_video = true},
       {.id = "b", .duration_ms = 1, .fps_num = 24, .fps_den = 1, .has_video = true}});
  EXPECT_EQ(facts.at("a").frame_count, 30);
  EXPECT_EQ(facts.at("b").frame_count, 1);
}

TEST(Solo, LeavesOnlySoloTracks) {
  const auto document = parse(json::parse(R"({"settings": {}, "tracks": [
      {"kind": "video", "id": "a", "name": "A"}, {"kind": "audio", "id": "b", "name": "B"}]})"));
  EXPECT_EQ(editor::with_solo(document, {}).tracks.size(), 2);
  EXPECT_EQ(editor::with_solo(document, {"gone"}).tracks.size(), 2);
  const auto solo = editor::with_solo(document, {"b"});
  ASSERT_EQ(solo.tracks.size(), 1);
  EXPECT_EQ(editor::track_id(solo.tracks[0]), "b");
}

}  // namespace
