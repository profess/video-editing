// Faces (plan 28 §4.4): joining what was found, the areas that cover faces, and the tools that blur
// and follow them. The expected values were worked out by hand from the plan.
#include <gtest/gtest.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <set>
#include <utility>

#include "agent/tools/face_areas.hpp"
#include "agent/tools/face_tools.hpp"
#include "agent/tools/perception.hpp"
#include "agent/tools/planned_edits.hpp"
#include "analysis/analyze.hpp"
#include "analysis/faces.hpp"
#include "analysis/motion.hpp"
#include "analysis/shots.hpp"
#include "document/animation.hpp"
#include "document/effects.hpp"
#include "document/masks.hpp"
#include "document/properties.hpp"
#include "document/time_map.hpp"
#include "footage/edit_issues.hpp"
#include "made_video.hpp"
#include "media/media_file.hpp"
#include "operations/apply_group.hpp"
#include "playback/scene.hpp"
#include "support.hpp"

extern "C" {
#include <libavutil/frame.h>
}

namespace {

namespace fs = std::filesystem;
using editor::Clip;
using editor::Face;
using editor::FaceBox;
using editor::FaceBoxes;
using editor::Ms;
using nlohmann::json;

// --- joining ---

/// One box in each picture from `from` to `to`, where `box` says.
template <class At>
void add(std::vector<FaceBoxes>& pictures, Ms from, Ms to, At box) {
  for (Ms at = from; at <= to; at += editor::kFaceStepMs) {
    FaceBox one = box(at);
    one.at_ms = at;
    const auto i = static_cast<std::size_t>(at / editor::kFaceStepMs);
    if (pictures.size() <= i) pictures.resize(i + 1);
    pictures[i].push_back(one);
  }
}
auto still(int x, int size = 100) {
  return [=](Ms) { return FaceBox{.x = x, .y = 400, .width = size, .height = size}; };
}

TEST(JoinFaces, ALongTakeHasOneFace) {
  std::vector<FaceBoxes> pictures;
  add(pictures, 0, 25'000, still(500));
  const auto faces = editor::join_faces(pictures, {}, 25'200);
  ASSERT_EQ(faces.size(), 1U);
  EXPECT_EQ(faces[0].boxes.size(), 126U);
  EXPECT_EQ(faces[0].boxes.back().at_ms, 25'000);
}

TEST(JoinFaces, KeepsFewBoxesOnlyBetweenCutsThatAreNear) {
  std::vector<FaceBoxes> pictures;
  add(pictures, 1200, 1400, still(500));
  EXPECT_TRUE(editor::join_faces(pictures, {}, 10'000).empty());
  EXPECT_EQ(editor::join_faces(pictures, {1000, 1500}, 10'000).size(), 1U);
  EXPECT_TRUE(editor::join_faces(pictures, {1000, 2000}, 10'000).empty());
}

TEST(JoinFaces, KeepsPeopleSideBySideApart) {
  std::vector<FaceBoxes> pictures;
  const auto moving = [](int from) {
    return [=](Ms at) {
      return FaceBox{.x = from + static_cast<int>(at / 20), .y = 400, .width = 100, .height = 100};
    };
  };
  add(pictures, 0, 4000, moving(200));
  add(pictures, 0, 4000, moving(320));
  const auto faces = editor::join_faces(pictures, {}, 5000);
  ASSERT_EQ(faces.size(), 2U);
  EXPECT_EQ(faces[0].id, 1);
  EXPECT_EQ(faces[0].boxes.back().x, 400);
  EXPECT_EQ(faces[1].boxes.back().x, 520);
}

TEST(JoinFaces, AGapOfASecondIsTheSameFace) {
  for (const auto& [back, count] : {std::pair<Ms, std::size_t>(1800, 1), {2200, 2}}) {
    std::vector<FaceBoxes> pictures;
    add(pictures, 0, 1000, still(500));  // and not for the 800 or 1200 ms that follow
    add(pictures, back, back + 1000, still(500));
    EXPECT_EQ(editor::join_faces(pictures, {}, 5000).size(), count) << back;
  }
}

TEST(JoinFaces, EndsAtACutAndCountsInOrderOfTime) {
  std::vector<FaceBoxes> pictures;
  add(pictures, 2000, 3000, still(800));
  add(pictures, 0, 3000, still(200));
  const auto faces = editor::join_faces(pictures, {1033}, 5000);
  ASSERT_EQ(faces.size(), 3U);
  EXPECT_EQ(faces[0].boxes.back().at_ms, 1000);
  EXPECT_EQ(faces[1].boxes.front().at_ms, 1200);
  EXPECT_EQ(faces[2].boxes.front().at_ms, 2000);
  EXPECT_EQ(faces[2].id, 3);
}

TEST(JoinFaces, SmoothsWithoutBreakingAStraightLine) {
  std::vector<FaceBoxes> pictures;
  add(pictures, 0, 1000, [](Ms at) {
    const int x = 500 + static_cast<int>(at / 10) + (at == 400 ? 30 : 0);
    return FaceBox{.x = x, .y = 400, .width = 100, .height = 100};
  });
  const auto faces = editor::join_faces(pictures, {}, 1200);
  ASSERT_EQ(faces.size(), 1U);
  std::vector<int> places;
  for (const FaceBox& box : faces[0].boxes) places.push_back(box.x);
  EXPECT_EQ(places, (std::vector<int>{500, 530, 550, 570, 580, 600}));
}

// --- fewer places ---

TEST(FacePlaces, LeavesOutWhatIsNearlyOnALine) {
  std::vector<FaceBox> boxes;
  for (Ms at = 0; at <= 2000; at += 200) {
    // Right for a second, then back.
    const int x = static_cast<int>(at <= 1000 ? at / 5 : 400 - at / 5) + 300;
    boxes.push_back({.at_ms = at, .x = x, .y = 400, .width = 200, .height = 200});
  }
  boxes[3].x += 9;  // less than 10
  std::vector<Ms> times;
  for (const FaceBox& box : editor::fewer(boxes)) times.push_back(box.at_ms);
  EXPECT_EQ(times, (std::vector<Ms>{0, 1000, 2000}));
  // A tenth of a small face is less.
  for (FaceBox& box : boxes) box.width = 40;
  EXPECT_GT(editor::fewer(boxes).size(), 3U);
}

// --- the tools ---

/// A face that stands still, found from `from` to `to`.
Face face(int id, Ms from, Ms to, int x, int y = 400, int width = 100, int height = 100) {
  Face result{.id = id};
  for (Ms at = from; at <= to; at += editor::kFaceStepMs) {
    result.boxes.push_back({.at_ms = at, .x = x, .y = y, .width = width, .height = height});
  }
  return result;
}

class Faces : public testing::Test {
 protected:
  void SetUp() override {
    context.assets.push_back({.id = "a1",
                              .duration_ms = 60'000,
                              .width = 1920,
                              .height = 1080,
                              .fps_num = 30,
                              .fps_den = 1,
                              .has_audio = true,
                              .original_filename = "talk.mp4"});
    context.assets.push_back(context.assets.front());
    context.assets.back().id = "a2";
    context.assets.back().original_filename = "walk.mp4";
    indexes["a1"].filename = "talk.mp4";
    indexes["a2"].filename = "walk.mp4";
    document = parse(json{{"settings", json::object()},
                          {"tracks", {{{"kind", "video"}, {"id", "main"}, {"name", "Main"}}}}});
    context.new_id = [count = std::make_shared<int>(0)] { return "n" + std::to_string(++*count); };
  }

  std::vector<Clip>& clips() { return *editor::clips_of(document.tracks.front()); }
  Clip& clip(std::size_t i = 0) { return clips().at(i); }
  /// Behind the others.
  void add_clip(Ms in, Ms out, const std::string& asset = "a1") {
    const Ms start = clips().empty() ? 0 : editor::end_ms(clips().back());
    clips().push_back({.id = "c" + std::to_string(clips().size() + 1),
                       .asset_id = asset,
                       .timeline_start_ms = start,
                       .source_in_ms = in,
                       .source_out_ms = out});
  }
  void know(std::vector<Face> faces, std::vector<Ms> cuts = {}, const std::string& asset = "a1") {
    indexes[asset].layers.faces = editor::Layer<editor::FacesData>{
        .status = editor::LayerStatus::ready,
        .data = editor::FacesData{.faces = std::move(faces), .cuts = std::move(cuts)}};
  }

  /// Plans an edit as the agent does and carries it out. The answer's notes.
  std::string use(const std::string& name, const json& params = json::object()) {
    const auto& tools = editor::planned_edit_tools();
    const auto tool = std::ranges::find(tools, name, &editor::PlannedEditTool::name);
    edit = tool->plan(document, generic(params), indexes, context.assets);
    if (!edit.requests.empty()) {
      document = editor::apply_group(document, edit.requests, context).document;
    }
    const auto note = edit.notes.get("note");
    return note ? note->to_string().value() : "";
  }
  /// The rule that refuses an edit.
  std::string refused(const std::string& name, const json& params) {
    try {
      use(name, params);
    } catch (const editor::OperationError& error) {
      return error.rule;
    }
    return "";
  }

  const editor::Effect* blurred(std::size_t i = 0) {
    for (const editor::Effect& effect : editor::effects_of(clip(i))) {
      if (editor::is_searched(effect)) return &effect;
    }
    return nullptr;
  }
  /// Whether a place of the file is covered at a source time.
  bool is_blurred_at(Ms at, double x, double y = 400, std::size_t i = 0) {
    const editor::Effect* effect = blurred(i);
    if (!effect) return false;
    const editor::Mask& mask = *effect->mask.value();
    if (!editor::is_known_at(mask, static_cast<double>(at))) return true;
    return std::ranges::any_of(mask.areas, [&](const editor::MaskArea& area) {
      const editor::AreaAt now = editor::area_at(area, static_cast<double>(at));
      return now.width > 0 &&
             std::hypot((x - now.x) / now.width * 2, (y - now.y) / now.height * 2) <= 1;
    });
  }
  std::vector<editor::Keyframe> keyframes(const std::string& property, std::size_t i = 0) {
    const auto* found = editor::keyframes_of(clip(i), property);
    return found ? *found : std::vector<editor::Keyframe>();
  }
  std::vector<int> values(const std::string& property) {
    std::vector<int> result;
    for (const editor::Keyframe& keyframe : keyframes(property)) result.push_back(keyframe.value);
    return result;
  }
  /// What `list_faces` answers about the main track.
  json list() {
    editor::PerceptionContext perception{.footage = indexes, .assets = context.assets};
    const auto& tools = editor::perception_tools();
    const auto tool = std::ranges::find(tools, "list_faces", &editor::PerceptionTool::name);
    return to_json(tool->run(document, generic(json::object()), perception).data);
  }
  void make_vertical() {
    document.settings.width = editor::IntBetween<16, 3840>(1080);
    document.settings.height = editor::IntBetween<16, 3840>(1920);
  }

  editor::EditContext context;
  editor::FootageIndexes indexes;
  editor::ProjectDocument document;
  editor::PlannedEdit edit;
};

TEST_F(Faces, AreCoveredFromALittleBeforeToALittleAfter) {
  add_clip(0, 10'000);
  know({face(1, 3000, 5000, 300)});
  EXPECT_NE(use("blur_faces").find("please check"), std::string::npos);
  ASSERT_TRUE(blurred());
  EXPECT_EQ(blurred()->type.name(), "blur");
  EXPECT_EQ(editor::values_of(*blurred(), 0).amount, 60);
  EXPECT_FALSE(is_blurred_at(1000, 300));
  EXPECT_FALSE(is_blurred_at(2799, 300));
  for (const Ms at : {2800, 3000, 4100, 5000, 5199}) EXPECT_TRUE(is_blurred_at(at, 300)) << at;
  EXPECT_FALSE(is_blurred_at(5200, 300));
  const editor::AreaAt area = editor::area_at(blurred()->mask.value()->areas.at(0), 4000);
  EXPECT_EQ(area.width, 140);
  EXPECT_EQ(area.height, 160);
  EXPECT_FALSE(is_blurred_at(4000, 400));
}

TEST_F(Faces, ShareAnAreaOneAfterTheOther) {
  add_clip(0, 10'000);
  know({face(1, 0, 2000, 200), face(2, 3000, 5000, 800)});
  use("blur_faces");
  EXPECT_EQ(blurred()->mask.value()->areas.size(), 1U);
  EXPECT_TRUE(is_blurred_at(1000, 200));
  EXPECT_FALSE(is_blurred_at(1000, 800));
  EXPECT_FALSE(is_blurred_at(2500, 200));
  EXPECT_FALSE(is_blurred_at(2500, 500));
  EXPECT_TRUE(is_blurred_at(3000, 800));

  know({face(1, 0, 3000, 200), face(2, 2000, 5000, 800)});
  use("blur_faces");
  EXPECT_EQ(blurred()->mask.value()->areas.size(), 2U);
  EXPECT_TRUE(is_blurred_at(2500, 200) && is_blurred_at(2500, 800));
}

TEST_F(Faces, KnowsThirtySecondsMoreThanTheClipShows) {
  add_clip(40'000, 50'000);
  know({face(1, 0, 59'800, 300)});
  use("blur_faces");
  const editor::SearchedRange range = *blurred()->mask.value()->searched.value();
  EXPECT_EQ(range.start_ms, 10'000);
  EXPECT_EQ(range.end_ms, 60'000);
  clip().source_in_ms = 35'000;  // trimmed
  EXPECT_FALSE(editor::shows_unsearched(clip()));
  EXPECT_TRUE(editor::find_issues(document, indexes, context.assets).empty());

  clip().source_in_ms = 5000;
  clip().source_out_ms = 15'000;
  EXPECT_TRUE(is_blurred_at(9999, 900));
  EXPECT_FALSE(is_blurred_at(10'001, 900));
  const auto issues = editor::find_issues(document, indexes, context.assets);
  ASSERT_EQ(issues.size(), 1U);
  EXPECT_EQ(issues[0].rule, "faces_not_searched");
  EXPECT_EQ(issues[0].item_id, "c1");
  Clip off = clip();
  off.disabled = editor::Disabled(true);
  EXPECT_FALSE(editor::shows_unsearched(off));

  use("blur_faces");  // makes it right, in the same effect
  EXPECT_EQ(editor::effects_of(clip()).size(), 1U);
  EXPECT_FALSE(editor::shows_unsearched(clip()));
  EXPECT_FALSE(is_blurred_at(5000, 900));
}

TEST_F(Faces, AnotherFileIsBlurredAsAWholeUntilItIsSearched) {
  add_clip(0, 10'000);
  know({face(1, 0, 9800, 300)});
  know({face(1, 0, 9800, 700)}, {}, "a2");
  use("blur_faces");
  document =
      editor::apply_group(
          document, {editor::request("replace_clip", {{"clip_id", "c1"}, {"asset_id", "a2"}})},
          context)
          .document;
  EXPECT_TRUE(is_blurred_at(1000, 50) && is_blurred_at(0, 950));
  EXPECT_TRUE(editor::shows_unsearched(clip()));
  use("blur_faces");
  EXPECT_TRUE(is_blurred_at(1000, 700));
  EXPECT_FALSE(is_blurred_at(1000, 300));
}

TEST_F(Faces, AClipWithoutAFaceGetsNothingAndLosesAnOldBlur) {
  add_clip(0, 10'000);
  add_clip(20'000, 30'000);
  know({face(1, 0, 9800, 300)});
  EXPECT_NE(use("blur_faces").find("no face was found in 1 clip"), std::string::npos);
  EXPECT_TRUE(blurred(0));
  EXPECT_FALSE(blurred(1));
  EXPECT_EQ(edit.count, 1);

  // R4-2: only a blur that is taken away is an edit.
  use("blur_faces", {{"clip_ids", {"c2"}}});
  EXPECT_TRUE(edit.requests.empty());
  know({});
  const std::string note = use("blur_faces", {{"clip_ids", {"c1"}}});
  EXPECT_NE(note.find("the old blur was taken off 1"), std::string::npos) << note;
  EXPECT_EQ(edit.requests.size(), 1U);
  EXPECT_FALSE(blurred(0));
  EXPECT_EQ(note.find("please check"), std::string::npos);
}

TEST_F(Faces, AreAddedToThoseThatAreBlurred) {
  add_clip(0, 10'000);
  know({face(1, 0, 9800, 200), face(2, 0, 9800, 500), face(3, 20'000, 21'000, 800)});
  EXPECT_NE(use("blur_faces", {{"faces", {1}}}).find("1 other face can still be seen"),
            std::string::npos);
  EXPECT_TRUE(is_blurred_at(1000, 200));
  EXPECT_FALSE(is_blurred_at(1000, 500));
  use("blur_faces", {{"faces", {2}}});
  EXPECT_TRUE(is_blurred_at(1000, 200) && is_blurred_at(1000, 500));

  EXPECT_NE(use("blur_faces", {{"faces", {3}}}).find("aren't in c1"), std::string::npos);
  EXPECT_TRUE(edit.requests.empty());
  EXPECT_EQ(refused("blur_faces", {{"faces", {4}}}), "params_invalid");

  use("blur_faces", {{"remove", true}});
  EXPECT_TRUE(editor::effects_of(clip()).empty());
  EXPECT_NE(use("blur_faces", {{"remove", true}}).find("no blurred faces"), std::string::npos);
  EXPECT_TRUE(edit.requests.empty());
  EXPECT_EQ(refused("blur_faces", {{"remove", true}, {"faces", {1}}}), "params_invalid");

  add_clip(0, 1000, "a2");
  know({face(1, 0, 800, 200)}, {}, "a2");
  EXPECT_EQ(refused("blur_faces", {{"faces", {1}}}), "params_invalid");
}

/// Looked at with a real face (plans/results/28): one over half of the picture could still be
/// recognised at 60.
TEST_F(Faces, AreBlurredMoreIfTheyAreLarge) {
  const auto strength = [&](int height) {
    clips().clear();
    add_clip(0, 10'000);
    know({face(1, 0, 9800, 500, 500, height / 2, height)});
    const bool said = use("blur_faces").find("may still be recognised") != std::string::npos;
    return std::pair(std::lround(editor::values_of(*blurred(), 0).amount), said);
  };
  EXPECT_EQ(strength(300), std::pair(60L, false));
  EXPECT_EQ(strength(450), std::pair(90L, false));
  EXPECT_EQ(strength(500), std::pair(100L, false));
  EXPECT_EQ(strength(700), std::pair(100L, true));
  // A strength that was asked for stays, but the answer says what it means.
  EXPECT_NE(use("blur_faces", {{"amount_percent", 30}}).find("may still be recognised"),
            std::string::npos);
  EXPECT_EQ(editor::values_of(*blurred(), 0).amount, 30);
}

TEST_F(Faces, KeepTheStrengthUnlessOneIsGiven) {
  add_clip(0, 10'000);
  know({face(1, 0, 9800, 300)});
  const auto other = [&](const char* mode) {
    document = editor::apply_group(
                   document,
                   {editor::request("set_effects",
                                    {{"clip_ids", rfl::Generic::Array{rfl::Generic("c1")}},
                                     {"effects", rfl::Generic::Array{editor::object(
                                                     {{"type", "blur"}, {"amount_percent", 5}})}},
                                     {"mode", mode}})},
                   context)
                   .document;
  };
  other("add");  // a light blur over the whole picture
  use("blur_faces");
  ASSERT_EQ(editor::effects_of(clip()).size(), 2U);
  EXPECT_EQ(blurred(), editor::effects_of(clip()).data());  // the first
  EXPECT_EQ(editor::values_of(editor::effects_of(clip())[1], 0).amount, 5);
  use("blur_faces");
  EXPECT_TRUE(edit.requests.empty());  // nothing is new

  use("blur_faces", {{"amount_percent", 90}});
  EXPECT_EQ(editor::values_of(*blurred(), 0).amount, 90);
  use("blur_faces", {{"effect", "pixelate"}});
  EXPECT_EQ(blurred()->type.name(), "pixelate");
  EXPECT_EQ(editor::values_of(*blurred(), 0).amount, 90);
  EXPECT_TRUE(is_blurred_at(1000, 300));
  EXPECT_EQ(editor::effects_of(clip()).size(), 2U);
  other("remove");
  ASSERT_EQ(editor::effects_of(clip()).size(), 1U);
  EXPECT_TRUE(blurred());

  // Switched off and behind another one: on, and the first again.
  std::vector<editor::Effect> effects = editor::effects_of(clip());
  effects[0].enabled = editor::EffectEnabled(false);
  effects.insert(effects.begin(), {.type = editor::EffectType::make<"mirror">()});
  clip().effects = std::optional(effects);
  use("blur_faces");
  EXPECT_EQ(blurred(), editor::effects_of(clip()).data());
  EXPECT_TRUE(editor::is_enabled(*blurred()));
  EXPECT_EQ(editor::values_of(*blurred(), 0).amount, 90);
}

TEST_F(Faces, AChangingStrengthIsReplacedOnlyByAGivenOne) {
  add_clip(0, 10'000);
  know({face(1, 0, 9800, 300)});
  use("blur_faces");
  std::vector<editor::Effect> effects = editor::effects_of(clip());
  editor::set_amount_keyframes(effects[0],
                               {{.at_ms = 0, .value = 20}, {.at_ms = 5000, .value = 80}});
  clip().effects = std::optional(effects);
  use("blur_faces", {{"effect", "pixelate"}});
  EXPECT_EQ(editor::amount_keyframes(*blurred()).size(), 2U);
  const editor::ProjectDocument before = document;
  const std::string note = use("blur_faces", {{"amount_percent", 90}});
  EXPECT_NE(note.find("the changing strength was replaced by 90"), std::string::npos) << note;
  EXPECT_FALSE(editor::is_amount_animated(*blurred()));
  EXPECT_EQ(editor::values_of(*blurred(), 0).amount, 90);
  EXPECT_TRUE(is_blurred_at(1000, 300));
}

TEST_F(Faces, ALargeFaceFits) {
  add_clip(0, 5000);
  know({face(1, 0, 59'800, 500, 500, 400, 700)});
  use("blur_faces");
  EXPECT_EQ(editor::area_at(blurred()->mask.value()->areas[0], 1000).height, 1120);
}

TEST_F(Faces, TheEightLargestAreCovered) {
  add_clip(0, 5000);
  std::vector<Face> crowd;
  for (int i = 0; i < 10; ++i) crowd.push_back(face(i + 1, 0, 4000, 50 + 100 * i, 400, 30 + i, 40));
  know(crowd);
  EXPECT_NE(use("blur_faces").find("2 smaller ones can still be seen"), std::string::npos);
  EXPECT_EQ(blurred()->mask.value()->areas.size(), 8U);
  EXPECT_FALSE(is_blurred_at(1000, 50) || is_blurred_at(1000, 150));
  for (int i = 2; i < 10; ++i) EXPECT_TRUE(is_blurred_at(1000, 50 + 100 * i)) << i;
}

TEST_F(Faces, AFaceOnlySeenInTheDissolveIsBlurred) {
  add_clip(0, 5000);
  add_clip(20'000, 25'000);
  clip(1).transition_in = std::optional(editor::TransitionIn{
      .type = editor::TransitionType::make<"dissolve">(), .duration_ms = 1000});
  know({face(1, 18'000, 19'600, 300)});  // seen from 19,500 on
  use("blur_faces");
  EXPECT_FALSE(blurred(0));
  EXPECT_TRUE(blurred(1));
  clip(1).transition_in = std::optional<editor::TransitionIn>();
  use("blur_faces");
  EXPECT_FALSE(blurred(1));
}

TEST_F(Faces, StabilisedClipsAreLeftOutAndNamed) {
  know({face(1, 0, 59'800, 300)});
  for (int i = 0; i < 40; ++i) add_clip(1000 * i, 1000 * i + 1000);
  const auto steady = [] {
    editor::Processing processing;
    processing.stabilise_percent = std::optional(editor::IntBetween<1, 100>(50));
    return std::optional(processing);
  }();
  clip(3).processing = steady;
  EXPECT_NE(use("blur_faces").find("c4 is stabilised, its faces can still be seen"),
            std::string::npos);
  EXPECT_EQ(edit.count, 39);
  EXPECT_FALSE(blurred(3));
  EXPECT_TRUE(blurred(4));
  use("blur_faces", {{"clip_ids", {"c4"}}});
  EXPECT_TRUE(edit.requests.empty());

  make_vertical();
  EXPECT_NE(use("follow_face", {{"clip_id", "c4"}})
                .find("c4 is stabilised, so the face may stand beside its place"),
            std::string::npos);
  EXPECT_FALSE(edit.requests.empty());
}

TEST_F(Faces, SaysWhyNothingIsKnown) {
  add_clip(0, 5000);
  EXPECT_NE(use("blur_faces").find("talk.mp4: not searched for faces yet"), std::string::npos);
  indexes["a1"].faces_off = true;
  EXPECT_NE(use("blur_faces").find("turned off in the settings"), std::string::npos);
  EXPECT_NE(use("follow_face", {{"clip_id", "c1"}}).find("turned off"), std::string::npos);
  EXPECT_TRUE(edit.requests.empty());
  know({face(1, 0, 4000, 300)});  // found before it was switched off
  use("blur_faces");
  EXPECT_TRUE(blurred());
  indexes["a1"].layers.faces = {.status = editor::LayerStatus::skipped};
  EXPECT_NE(use("blur_faces").find("photos"), std::string::npos);
  EXPECT_TRUE(blurred());  // what is there stays
  EXPECT_EQ(refused("blur_faces", {{"clip_ids", {"nope"}}}), "clip_not_found");
}

/// Every undo step stores the whole document, so the places must stay few (plan 28 §5).
TEST_F(Faces, ALongInterviewStaysSmall) {
  constexpr Ms kLength = 30 * 60'000;
  for (editor::AssetInfo& asset : context.assets) asset.duration_ms = kLength;
  Face speaker{.id = 1};
  for (Ms at = 0; at < kLength; at += 200) {
    // Leans to and fro within 5 s, and no box is quite where it should be.
    const double lean = 60 * std::sin(static_cast<double>(at) / 800);
    const auto shaky = static_cast<int>(at / 200 * 7919 % 9) - 4;
    speaker.boxes.push_back({.at_ms = at,
                             .x = 500 + static_cast<int>(lean) + shaky,
                             .y = 400 - shaky,
                             .width = 150 + shaky,
                             .height = 260 - shaky});
  }
  know({speaker});
  for (int i = 0; i < 100; ++i) add_clip(i * 18'000, (i + 1) * 18'000);  // cut 100 times
  const std::size_t before = editor::write_document(document).size();
  use("blur_faces");
  EXPECT_EQ(edit.count, 100);
  const std::size_t after = editor::write_document(document).size();
  RecordProperty("bytes", std::to_string(after - before));
  std::cout << "100 blurred clips: " << (after - before) / 1000 << " kB\n";
  EXPECT_LT(after - before, 2'000'000U);
}

// --- at a cut ---

/// Around the cut at 1033 ms, in every picture of the project the faces of the shot that is shown
/// are covered.
struct CutCase {
  int faces;
  Ms source_in;
  int speed;
  Ms start;
};
class AtACut : public Faces, public testing::WithParamInterface<CutCase> {
 protected:
  void SetUp() override {
    Faces::SetUp();
    Clip first{.id = "c1",
               .asset_id = "a1",
               .timeline_start_ms = GetParam().start,
               .source_in_ms = GetParam().source_in,
               .source_out_ms = 4000};
    editor::set_speed(first, GetParam().speed);
    clips().push_back(first);
  }
};

TEST_P(AtACut, TheShownFacesAreCovered) {
  std::vector<Face> faces;
  for (int i = 0; i < GetParam().faces; ++i) {
    faces.push_back(face(i + 1, 0, 1000, 100 + 200 * i, 250, 80, 100));
    faces.push_back(face(i + 11, 1200, 3800, 100 + 200 * i, 750, 80, 100));
  }
  know(faces, {1033});
  use("blur_faces");
  ASSERT_TRUE(blurred());
  EXPECT_LE(blurred()->mask.value()->areas.size(), 8U);
  const editor::Facts facts = editor::facts_of(context.assets);
  bool saw_old = false;
  bool saw_new = false;
  const auto frames = editor::end_ms(clip()) * 60 / 1000;
  for (std::int64_t frame = GetParam().start * 60 / 1000 + 1; frame < frames; ++frame) {
    const auto layers = editor::scene_at(document, frame, facts);
    const auto& layer = std::get<editor::VideoLayer>(layers.at(0));
    const bool old =
        layer.source_frame < 31;  // the picture at 1033 ms is the first of the new shot
    (old ? saw_old : saw_new) = true;
    const auto& mask = layer.effects.at(0).mask;
    ASSERT_TRUE(mask);
    for (int i = 0; i < GetParam().faces; ++i) {
      const double x = 0.1 + 0.2 * i;
      const double y = old ? 0.25 : 0.75;
      for (const auto& [dx, dy] : {std::pair(0.0, 0.0),
                                   {0.04, 0.0},
                                   {-0.04, 0.0},
                                   {0.0, 0.05},
                                   {0.0, -0.05},
                                   {0.03, 0.04},
                                   {-0.03, -0.04}}) {
        EXPECT_TRUE(std::ranges::any_of(mask->areas,
                                        [&](const auto& area) {
                                          return std::hypot((x + dx - area.x) / area.width * 2,
                                                            (y + dy - area.y) / area.height * 2) <=
                                                 1;
                                        }))
            << "frame " << frame << ", picture " << layer.source_frame << ", face " << i;
      }
    }
    // Away from the cut nothing else is covered.
    if (std::abs(layer.source_frame - 31) > 3) EXPECT_EQ(mask->areas.size(), GetParam().faces);
  }
  EXPECT_TRUE(saw_old && saw_new);
}

TEST_P(AtACut, TheFollowedFaceIsInPlaceInTheSamePicture) {
  make_vertical();
  know({face(1, 0, 1000, 300), face(2, 1200, 3800, 700)}, {1033});
  use("follow_face", {{"clip_id", "c1"}});
  const editor::Facts facts = editor::facts_of(context.assets);
  const auto frames = editor::end_ms(clip()) * 60 / 1000;
  for (std::int64_t frame = GetParam().start * 60 / 1000 + 1; frame < frames; ++frame) {
    const auto layers = editor::scene_at(document, frame, facts);
    const auto& layer = std::get<editor::VideoLayer>(layers.at(0));
    EXPECT_NEAR(layer.place.centre_x, 540 + (layer.source_frame < 31 ? 0.63 : -0.63) * 1080, 0.01)
        << frame;
  }
}

INSTANTIATE_TEST_SUITE_P(, AtACut,
                         testing::Values(CutCase{1, 0, 100, 0}, CutCase{5, 0, 100, 0},
                                         CutCase{5, 16, 100, 0}, CutCase{5, 16, 50, 0},
                                         CutCase{5, 7, 130, 1008}, CutCase{1, 16, 230, 1008}));

// --- clips whose time runs otherwise (plan 27) ---

/// What a retimed clip shows of 0 to 3 s, with a cut at 1033 ms.
struct RetimedCase {
  const char* name;
  std::vector<editor::TimeLine> lines;
  bool one_direction = true;
};
void PrintTo(const RetimedCase& c, std::ostream* out) { *out << c.name; }

class Retimed : public Faces, public testing::WithParamInterface<RetimedCase> {
 protected:
  void SetUp() override {
    Faces::SetUp();
    add_clip(0, 3000);
    editor::set_lines(clip(), GetParam().lines);
  }
};

TEST_P(Retimed, TheShownFacesAreCovered) {
  std::vector<Face> faces;
  for (int i = 0; i < 5; ++i) {
    faces.push_back(face(i + 1, 0, 1000, 100 + 200 * i, 250, 80, 100));
    faces.push_back(face(i + 11, 1200, 3800, 100 + 200 * i, 750, 80, 100));
  }
  know(faces, {1033});
  use("blur_faces");
  ASSERT_TRUE(blurred());
  EXPECT_FALSE(editor::shows_unsearched(clip()));
  const editor::Facts facts = editor::facts_of(context.assets);
  const std::int64_t frames = editor::end_ms(clip()) * 60 / 1000;
  for (std::int64_t frame = 0; frame < frames; ++frame) {
    const auto layers = editor::scene_at(document, frame, facts);
    const auto& layer = std::get<editor::VideoLayer>(layers.at(0));
    const double y = layer.source_frame < 31 ? 0.25 : 0.75;
    const auto& mask = layer.effects.at(0).mask;
    ASSERT_TRUE(mask);
    for (int i = 0; i < 5; ++i) {
      for (const double side : {-0.04, 0.0, 0.04}) {
        EXPECT_TRUE(std::ranges::any_of(mask->areas,
                                        [&](const auto& area) {
                                          return std::hypot(
                                                     (0.1 + 0.2 * i + side - area.x) / area.width,
                                                     (y - area.y) / area.height) <= 0.5;
                                        }))
            << "frame " << frame << ", picture " << layer.source_frame << ", face " << i;
      }
    }
  }
}

TEST_P(Retimed, TheFollowedFaceIsInPlaceInTheSamePicture) {
  make_vertical();
  know({face(1, 0, 1000, 300), face(2, 1200, 3800, 700)}, {1033});
  const std::string note = use("follow_face", {{"clip_id", "c1"}});
  if (!GetParam().one_direction) {
    EXPECT_NE(note.find("can't get keyframes"), std::string::npos) << note;
    EXPECT_TRUE(edit.requests.empty());
    return;
  }
  const editor::Facts facts = editor::facts_of(context.assets);
  bool saw_old = false;
  bool saw_new = false;
  const std::int64_t frames = editor::end_ms(clip()) * 60 / 1000;
  for (std::int64_t frame = 0; frame < frames; ++frame) {
    const auto layers = editor::scene_at(document, frame, facts);
    const auto& layer = std::get<editor::VideoLayer>(layers.at(0));
    const bool old = layer.source_frame < 31;
    (old ? saw_old : saw_new) = true;
    EXPECT_NEAR(layer.place.centre_x, 540 + (old ? 0.63 : -0.63) * 1080, 0.01) << frame;
  }
  EXPECT_TRUE(saw_old && saw_new);
}

INSTANTIATE_TEST_SUITE_P(
    , Retimed,
    testing::Values(
        RetimedCase{"backwards", {{0, 3000, 3000, 0}}},
        RetimedCase{"backwards, half speed", {{0, 6000, 3000, 0}}},
        RetimedCase{"backwards, a tenth of the speed", {{0, 30'000, 3000, 0}}},
        RetimedCase{"backwards, 2.3 times", {{0, 1304, 3000, 0}}},
        RetimedCase{"faster and faster", {{0, 2000, 0, 1000}, {2000, 2500, 1000, 3000}}},
        RetimedCase{"there and back", {{0, 3000, 0, 3000}, {3000, 6000, 3000, 0}}, false},
        RetimedCase{"a freeze at the cut",
                    {{0, 1033, 0, 1033}, {1033, 2000, 1033, 1033}, {2000, 3967, 1033, 3000}},
                    false},
        RetimedCase{"only a freeze before the cut", {{0, 1000, 1000, 1000}}, false}));

/// A freeze at a clip's out point shows the picture before it, which belongs to the shot before.
TEST_F(Faces, AFreezeAtTheEndOfAShotIsBlurred) {
  add_clip(0, 1033);
  editor::set_lines(clip(), {{0, 1000, 1033, 1033}});
  know({face(1, 0, 1000, 300), face(2, 1200, 3800, 700)}, {1033});
  use("blur_faces");
  ASSERT_TRUE(blurred());
  const auto layers = editor::scene_at(document, 10, editor::facts_of(context.assets));
  const auto& layer = std::get<editor::VideoLayer>(layers.at(0));
  EXPECT_EQ(layer.source_frame, 30);
  ASSERT_TRUE(layer.effects.at(0).mask);
  EXPECT_TRUE(std::ranges::any_of(layer.effects.at(0).mask->areas, [](const auto& area) {
    return std::abs(area.x - 0.3) < 0.01 && area.width > 0;
  }));
}

/// Both pictures of a push are in one layer, each with its own blur.
TEST_F(Faces, AreCoveredInBothPicturesOfATransition) {
  add_clip(10'000, 15'000);
  add_clip(30'000, 35'000);
  editor::set_lines(clip(1), {{0, 5000, 35'000, 30'000}});
  clip(1).transition_in = std::optional(
      editor::TransitionIn{.type = editor::TransitionType::make<"push">(), .duration_ms = 1000});
  // Seen only while the first clip goes out, and before the second, backwards, comes in.
  know({face(1, 15'300, 15'500, 300), face(2, 35'300, 35'500, 700)});
  use("blur_faces");
  ASSERT_TRUE(blurred(0) && blurred(1));
  const auto layers =
      editor::scene_at(document, 4700 * 60 / 1000, editor::facts_of(context.assets));
  const auto& both = std::get<editor::TransitionLayer>(layers.at(0));
  EXPECT_TRUE(both.before.effects.at(0).mask);
  EXPECT_TRUE(both.after.effects.at(0).mask);
}

TEST_F(Faces, AreListedWhereAClipThatRunsBackwardsShowsThem) {
  add_clip(0, 10'000);
  editor::set_lines(clip(), {{0, 10'000, 10'000, 0}});
  know({face(1, 1200, 2800, 300)});  // 200 ms more on both sides
  const json faces = list();
  ASSERT_EQ(faces.at("faces").size(), 1U);
  EXPECT_EQ(faces.at("faces")[0].at("start_ms"), 7000);
  EXPECT_EQ(faces.at("faces")[0].at("end_ms"), 9000);
}

// --- following ---

TEST_F(Faces, FollowingKeepsTheFaceInTheMiddle) {
  make_vertical();
  add_clip(0, 25'000);
  know({face(1, 0, 59'800, 700)});
  use("follow_face", {{"clip_id", "c1"}});
  EXPECT_EQ(editor::scale_percent(clip()), 316);  // 1920 / 608, rounded up
  EXPECT_EQ(editor::x_percent(clip()), -63);      // 0.2 * 3412.8 / 1080
  EXPECT_EQ(editor::y_percent(clip()), 0);        // it just covers the height
  clip().flip_x = editor::FlipX(true);
  use("follow_face", {{"clip_id", "c1"}});
  EXPECT_EQ(editor::x_percent(clip()), 63);
}

TEST_F(Faces, FollowingMovesWithTheFaceWithoutJumps) {
  make_vertical();
  add_clip(0, 25'000);
  Face walker{.id = 1};
  for (Ms at = 0; at <= 25'000; at += 200) {  // stands, walks for 10 s, stands
    const Ms walked = std::clamp<Ms>(at - 5000, 0, 10'000);
    walker.boxes.push_back({.at_ms = at,
                            .x = 400 + static_cast<int>(walked / 50),
                            .y = 400,
                            .width = 100,
                            .height = 100});
  }
  know({walker});
  use("follow_face", {{"clip_id", "c1"}});
  const auto frames = keyframes("x_percent");
  ASSERT_GE(frames.size(), 4U);
  EXPECT_LE(frames.size(), 10U);
  EXPECT_EQ(frames.front().value, 32);  // 0.1 * 316
  EXPECT_EQ(frames.back().value, -32);
  for (std::size_t i = 0; i < frames.size(); ++i) {
    const std::string easing = frames[i].easing.value().name();
    const std::size_t left = frames.size() - 1 - i;
    EXPECT_EQ(easing, left == 0 ? "hold" : i == 0 || left == 1 ? "ease_in_out" : "linear") << i;
  }
  EXPECT_NEAR(editor::value_at(clip(), "x_percent", 10'000, 0), 0, 3);
}

TEST_F(Faces, FollowingChoosesAgainInEveryShot) {
  make_vertical();
  add_clip(0, 4000);
  know({face(1, 0, 1800, 300), face(2, 2000, 3800, 700), face(3, 0, 1800, 800, 400, 50, 50)},
       {2000});
  use("follow_face", {{"clip_id", "c1"}});
  EXPECT_EQ(values("x_percent"), (std::vector<int>{63, -63}));
  for (const auto& keyframe : keyframes("x_percent")) {
    EXPECT_EQ(keyframe.easing.value().name(), "hold");
  }
  // The smaller face 3, only in its own shot. 0.3 * 316 is 94.8.
  use("follow_face", {{"clip_id", "c1"}, {"face", 3}});
  EXPECT_EQ(values("x_percent"), (std::vector<int>{-95, -63}));

  know({face(1, 0, 1800, 300), face(2, 4000, 5800, 700)}, {2000, 4000});
  clip().source_out_ms = 6000;
  const std::string note = use("follow_face", {{"clip_id", "c1"}});
  EXPECT_EQ(values("x_percent"), (std::vector<int>{63, 0, -63}));
  EXPECT_NE(note.find("old keyframes"), std::string::npos);
}

TEST_F(Faces, FollowingZoomsOnlyAsFarAsTheFaceStaysInside) {
  make_vertical();
  add_clip(0, 5000);
  know({face(1, 0, 4800, 800)});
  const std::string note = use("follow_face", {{"clip_id", "c1"}, {"zoom_percent", 200}});
  EXPECT_NE(note.find("the zoom was lowered to 105"), std::string::npos) << note;
  EXPECT_EQ(editor::scale_percent(clip()), 332);  // 316 * 1.05 = 331.8
  EXPECT_EQ(editor::x_percent(clip()), -100);
}

TEST_F(Faces, FollowingDoesNothingIfThePictureCannotMove) {
  add_clip(0, 5000);
  know({face(1, 0, 4800, 700)});
  EXPECT_NE(use("follow_face", {{"clip_id", "c1"}}).find("just fills the video"),
            std::string::npos);
  EXPECT_TRUE(edit.requests.empty());
  // With a zoom there is room: half of the canvas on each side.
  use("follow_face", {{"clip_id", "c1"}, {"zoom_percent", 200}});
  EXPECT_EQ(editor::x_percent(clip()), -40);  // 0.2 * 2
  EXPECT_EQ(editor::y_percent(clip()), 10);   // -10 + 0.1 * 2
  know({});
  EXPECT_NE(use("follow_face", {{"clip_id", "c1"}}).find("no face was found"), std::string::npos);
  EXPECT_TRUE(edit.requests.empty());
  clip().rotation_degrees = editor::RotationDegrees(10);
  EXPECT_EQ(refused("follow_face", {{"clip_id", "c1"}}), "params_invalid");
}

// --- list_faces ---

TEST_F(Faces, AreListedLongestFirst) {
  add_clip(1000, 11'000);
  know({face(1, 2000, 3000, 300), face(2, 2000, 8000, 700), face(3, 20'000, 21'000, 500)});
  use("blur_faces", {{"faces", {1}}});
  const json seen = list();
  EXPECT_EQ(seen.at("total"), 2);
  EXPECT_EQ(seen.at("faces").at(0), json({{"face", 2},
                                          {"clip_id", "c1"},
                                          {"start_ms", 800},
                                          {"end_ms", 7200},
                                          {"x_percent", 70},
                                          {"y_percent", 40},
                                          {"width_percent", 10},
                                          {"height_percent", 10},
                                          {"blurred", false}}));
  EXPECT_EQ(seen.at("faces").at(1).at("blurred"), true);
}

// --- the analyzer ---

TEST(FacesLayer, LooksAtThePictureOfTheTime) {
  const fs::path file = fs::temp_directory_path() / ("faces-" + std::to_string(getpid()) + ".mp4");
  // Picture i has the brightness 40 + 5 i.
  write_gray_video(file, 320, 180, {30, 1}, 30, [](int i, int, int) { return 40.0 + 5 * i; });
  std::vector<int> pictures;
  editor::run_filters(file, editor::MediaKind::video, editor::kFacePictures,
                      [&](const AVFrame& frame, std::int64_t) {
                        const int middle = frame.data[0][90 * frame.linesize[0] + 160];
                        pictures.push_back(static_cast<int>(std::lround((middle - 40) / 5.0)));
                        return true;
                      });
  fs::remove(file);
  ASSERT_GE(pictures.size(), 5U);
  pictures.resize(5);
  EXPECT_EQ(pictures, (std::vector<int>{0, 6, 12, 18, 24}));  // 0, 0.2, 0.4 s
}

/// Real pictures, with Apple's Vision.
TEST(FacesLayer, FindsAFaceThatMoves) {
  editor::FacesData data;
  try {
    data = editor::find_faces(fs::path(FIXTURES_DIR) / "media" / "face.mp4", 2000, {});
  } catch (const editor::MediaError& error) {
    GTEST_SKIP() << error.what();  // a virtual machine may lack what Vision needs
  }
  ASSERT_EQ(data.faces.size(), 1U);
  const std::vector<FaceBox>& boxes = data.faces[0].boxes;
  EXPECT_GE(boxes.size(), 10U);
  // The middle of the face is at 158 and 85 of 640 x 360 in the first picture, and goes right by
  // 100 pixels a second.
  for (const FaceBox& box : boxes) {
    EXPECT_NEAR(box.x, 247 + 0.15625 * static_cast<double>(box.at_ms), 20) << box.at_ms;
    EXPECT_NEAR(box.y, 236, 40);
    EXPECT_NEAR(box.width, 120, 60);
  }
}

TEST(FacesLayer, IsMadeOnlyIfItIsWanted) {
  const auto file = fs::path(FIXTURES_DIR) / "media" / "cuts.mkv";
  const editor::MediaFacts facts{.duration_ms = 12'000, .has_audio = false, .has_video = true};
  const editor::FootageLayers without = editor::analyze(file, facts, {.faces = false});
  EXPECT_TRUE(editor::is_pending(without.faces));
  EXPECT_FALSE(editor::has_work(without, false, false, false));
  EXPECT_TRUE(editor::has_work(without, false, false, true));
  const editor::FootageLayers with = editor::analyze(file, facts, {}, without);
  const editor::FacesData* data = editor::ready(with.faces);
  ASSERT_TRUE(data);
  EXPECT_TRUE(data->faces.empty());  // coloured areas
  // The cuts of the picture, not the shots of at least a second.
  ASSERT_EQ(data->cuts.size(), 3U);
  EXPECT_NEAR(static_cast<double>(data->cuts[0]), 4000, 50);
  EXPECT_NEAR(static_cast<double>(data->cuts[1]), 7500, 50);
  EXPECT_NEAR(static_cast<double>(data->cuts[2]), 11'000, 50);
  const auto photo = editor::analyze(
      fs::path(FIXTURES_DIR) / "media" / "opaque.png",
      {.duration_ms = 5000, .has_audio = false, .has_video = true, .is_still = true}, {});
  EXPECT_EQ(photo.faces->status, editor::LayerStatus::skipped);
}

/// By hand: `FACE_VIDEO=<file>` says how long the search takes next to the motion layer, and what
/// it finds.
TEST(FacesLayer, MeasuresAVideo) {
  const char* file = std::getenv("FACE_VIDEO");
  if (!file) GTEST_SKIP() << "no FACE_VIDEO";
  const auto seconds = [](const auto& work) {
    const auto start = std::chrono::steady_clock::now();
    work();
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
  };
  Ms length = 0;
  const auto on_position = [&](Ms at) { length = std::max(length, at); };
  std::cout << "motion " << seconds([&] { editor::measure_motion(file, on_position); }) << " s\n";
  std::vector<Ms> cuts;
  std::cout << "cuts " << seconds([&] { cuts = editor::detect_cuts(file, length); }) << " s\n";
  editor::FacesData data;
  std::cout << "faces " << seconds([&] { data = editor::find_faces(file, length, cuts); })
            << " s for " << length << " ms\n";
  for (const Face& face : data.faces) {
    const FaceBox& box = face.boxes.front();
    std::cout << face.id << ": " << box.at_ms << "-" << face.boxes.back().at_ms << " at " << box.x
              << ", " << box.y << ", size " << box.width << " x " << box.height << "\n";
  }
}

}  // namespace
