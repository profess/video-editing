// src/playback/ against its cases (cases/playback/), and solo.
#include <gtest/gtest.h>

#include <nlohmann/json.hpp>
#include <string>
#include <variant>

#include "document/animation.hpp"
#include "document/properties.hpp"
#include "playback/audio_plan.hpp"
#include "playback/scene.hpp"
#include "playback/shake.hpp"
#include "playback/text_layout.hpp"
#include "playback/text_motion.hpp"
#include "support.hpp"

namespace {

using nlohmann::json;

const std::filesystem::path kCases = PLAYBACK_CASES_DIR;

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

TEST(SceneAt, PlaysTransitions) {
  for (const json& row : read_json(kCases / "transitions.json")) {
    const auto document = parse(row.at("document"));
    const auto facts = facts_of({{"facts", row.at("assets")}});
    for (const auto& [frame, expected] : row.at("frames").items()) {
      SCOPED_TRACE(row.at("name").get<std::string>() + ", frame " + frame);
      const auto layers = editor::scene_at(document, std::stoll(frame), facts);
      ASSERT_EQ(layers.size(), expected.size());
      for (std::size_t i = 0; i < layers.size(); ++i) {
        const json& e = expected[i];
        if (const auto* solid = std::get_if<editor::SolidLayer>(&layers[i])) {
          EXPECT_EQ(solid->color == "#FFFFFF" ? "white" : "black", e.at(0));
          EXPECT_NEAR(solid->opacity, e.at(1), 1e-9);
        } else {
          const auto& video = std::get<editor::VideoLayer>(layers[i]);
          EXPECT_EQ(video.clip_id, e.at(0).get<std::string>());
          EXPECT_EQ(video.source_frame, e.at(1));
          EXPECT_NEAR(video.place.opacity, e.at(2), 1e-9);
        }
      }
    }
  }
}

TEST(SceneAt, ShowsAStillAtAnyTime) {
  const editor::Facts facts = editor::facts_of(
      {{.id = "a1", .duration_ms = 5000, .width = 4, .height = 2, .fps_num = 1, .is_still = true}});
  EXPECT_EQ(facts.at("a1").frame_count, 1);
  editor::Clip clip{.id = "A", .asset_id = "a1", .source_in_ms = -2000, .source_out_ms = 9000};
  for (const std::int64_t frame : {-10, 0, 30, 329}) {
    EXPECT_EQ(editor::source_frame(clip, frame, 30, facts.at("a1")), 0) << frame;
  }
  clip.source_out_ms = 5000;
  EXPECT_EQ(editor::source_at(clip, 1000), -1000);
  EXPECT_EQ(editor::timeline_at(clip, -1000), 1000);
}

/// Two clips of 5 s, the second with a transition of half a second, at 30 fps.
editor::ProjectDocument two_clips(const std::string& kind, const std::string& transition,
                                  int source_in = 10'000) {
  const auto clip = [&](const char* id, int start, int in) -> json {
    return {{"id", id},
            {"asset_id", "a1"},
            {"timeline_start_ms", start},
            {"source_in_ms", in},
            {"source_out_ms", in + 5000}};
  };
  json second = clip("B", 5000, source_in);
  second["transition_in"] = {{"type", transition}, {"duration_ms", 500}};
  const json track = {
      {"kind", kind}, {"id", "t"}, {"name", "T"}, {"clips", {clip("A", 0, 0), second}}};
  return parse({{"settings", {{"fps", 30}}}, {"tracks", {track}}});
}
const editor::Facts kFacts = {{"a1",
                               {.rate = {30, 1},
                                .frame_count = 900,
                                .width = 1920,
                                .height = 1080,
                                .has_video = true,
                                .has_audio = true}}};

std::vector<editor::SceneLayer> in_transition(const std::string& type, std::int64_t frame,
                                              const json& settings = json::object()) {
  editor::ProjectDocument document = two_clips("video", type);
  auto& clips = *editor::clips_of(document.tracks[0]);
  if (settings.contains("color")) {
    clips[1].transition_in.value()->color = std::optional(editor::Color(settings["color"]));
  }
  if (settings.contains("easing")) {
    clips[1].transition_in.value()->easing =
        std::optional(editor::TransitionEasing::ReflectionType::value_type::from_string(
                          settings["easing"].get<std::string>())
                          .value());
  }
  return editor::scene_at(document, frame, kFacts);
}

/// The transition is from frame 143 to 158; its progress at frame f is (f - 142) / 16.
TEST(SceneAt, GivesBothClipsToATransitionThatMixesThem) {
  const auto layers = in_transition("push", 146);
  ASSERT_EQ(layers.size(), 1U);
  const auto& push = std::get<editor::TransitionLayer>(layers[0]);
  EXPECT_EQ(push.before.clip_id, "A");
  EXPECT_EQ(push.before.source_frame, 146);
  EXPECT_EQ(push.after.clip_id, "B");
  EXPECT_EQ(push.after.source_frame, 296);
  EXPECT_EQ(push.angle, 180);
  EXPECT_NEAR(push.progress, 0.15625, 1e-9);  // 3/16 - 2/64: a quarter of the way, eased
  EXPECT_NEAR(std::get<editor::TransitionLayer>(in_transition("wipe", 146)[0]).progress, 0.25,
              1e-9);
  EXPECT_TRUE(std::holds_alternative<editor::VideoLayer>(in_transition("push", 142)[0]));
  EXPECT_TRUE(std::holds_alternative<editor::VideoLayer>(in_transition("push", 158)[0]));
}

TEST(SceneAt, AppliesTheCurveToTheOldKindsToo) {
  const auto layers = in_transition("dissolve", 146, {{"easing", "ease_in"}});
  EXPECT_NEAR(std::get<editor::VideoLayer>(layers.at(1)).place.opacity, 0.0625, 1e-9);
}

TEST(SceneAt, DipsInAColour) {
  const auto layers = in_transition("dip_to_color", 146, {{"color", "#12AB34"}});
  ASSERT_EQ(layers.size(), 2U);
  EXPECT_EQ(std::get<editor::VideoLayer>(layers[0]).clip_id, "A");
  const auto& solid = std::get<editor::SolidLayer>(layers[1]);
  EXPECT_EQ(solid.color, "#12AB34");
  EXPECT_NEAR(solid.opacity, 0.5, 1e-9);
}

TEST(SceneAt, BlursAndBreaksAroundTheCut) {
  const auto amount = [](const editor::SceneLayer& layer, const std::string& type) {
    const auto& effects = std::get<editor::VideoLayer>(layer).effects;
    EXPECT_EQ(effects.size(), 1U);
    EXPECT_EQ(effects.at(0).kind->type, type);
    return effects.at(0).values.amount;
  };
  const auto blurred = in_transition("blur_dissolve", 146);  // 60 * (1 - 0.5)
  ASSERT_EQ(blurred.size(), 2U);
  EXPECT_EQ(amount(blurred[0], "blur"), 30);
  EXPECT_EQ(amount(blurred[1], "blur"), 30);
  EXPECT_NEAR(std::get<editor::VideoLayer>(blurred[1]).place.opacity, 0.25, 1e-9);
  const auto before = in_transition("glitch_cut", 146);
  ASSERT_EQ(before.size(), 1U);
  EXPECT_EQ(std::get<editor::VideoLayer>(before[0]).clip_id, "A");
  EXPECT_EQ(amount(before[0], "glitch"), 50);
  EXPECT_EQ(std::get<editor::VideoLayer>(in_transition("glitch_cut", 150)[0]).clip_id, "B");
}

TEST(SceneAt, FadesTheOldClipOutUnderATransparentPicture) {
  const auto opacities = [](int transparent_permille) {
    editor::Facts facts = kFacts;
    facts["a1"].transparent_permille = transparent_permille;
    const auto layers = editor::scene_at(two_clips("video", "dissolve"), 150, facts);
    return std::pair(std::get<editor::VideoLayer>(layers.at(0)).place.opacity,
                     std::get<editor::VideoLayer>(layers.at(1)).place.opacity);
  };
  const double half = 0.5;  // the 8th of 15 frames
  EXPECT_EQ(opacities(0), std::pair(1.0, half));
  EXPECT_EQ(opacities(10), std::pair(1.0, half));  // a screenshot with round corners
  EXPECT_EQ(opacities(11), std::pair(half, half));
}

TEST(SceneAt, FadesTheOldClipOutUnderAGreenScreen) {
  const auto opacity_of_old = [](const char* type, std::optional<int> amount) {
    editor::ProjectDocument document = two_clips("video", "dissolve");
    editor::Effect effect{.type = editor::EffectType::from_string(type).value()};
    if (amount) effect.amount_percent = std::optional(editor::IntBetween<-100, 100>(*amount));
    auto& track = rfl::get<editor::VideoTrack>(document.tracks.at(0).variant());
    track.clips.value().at(1).effects = std::optional(std::vector{effect});
    const auto layers = editor::scene_at(document, 150, kFacts);
    return std::get<editor::VideoLayer>(layers.at(0)).place.opacity;
  };
  EXPECT_EQ(opacity_of_old("invert", {}), 1);
  EXPECT_EQ(opacity_of_old("chroma_key", {}), 0.5);
  EXPECT_EQ(opacity_of_old("luma_key", {}), 0.5);
  EXPECT_EQ(opacity_of_old("chroma_key", 0), 1);  // does nothing now
}

TEST(SceneAt, PutsShapesBelowTheTextsOfTheirTrack) {
  const editor::ProjectDocument document = parse(json::parse(R"({
      "settings": {"width": 1000, "height": 500, "fps": 30},
      "tracks": [
        {"kind": "video", "id": "main", "name": "Main"},
        {"kind": "overlay", "id": "o", "name": "O",
         "items": [{"id": "t", "text": "Hi", "timeline_start_ms": 0, "duration_ms": 2000}],
         "shapes": [
           {"id": "a", "shape": "star", "timeline_start_ms": 0, "duration_ms": 2000,
            "style": {"x_percent": 10, "y_percent": -25.5, "height_percent": 1.5,
                      "reveal": "right"}},
           {"id": "b", "shape": "arrow", "timeline_start_ms": 500, "duration_ms": 1000,
            "style": {}, "animations": [
              {"property": "scale_percent", "keyframes": [
                {"at_ms": 0, "value": 100}, {"at_ms": 1000, "value": 200}]},
              {"property": "y_percent", "keyframes": [
                {"at_ms": 0, "value": 0}, {"at_ms": 1000, "value": 200}]}]}]}]})"));
  const auto layers = editor::scene_at(document, 30, {});  // at 1 s
  ASSERT_EQ(layers.size(), 3U);
  const auto& star = std::get<editor::ShapeLayer>(layers[0]);
  EXPECT_EQ(star.item_id, "a");
  EXPECT_DOUBLE_EQ(star.place.centre_x, 600);
  EXPECT_DOUBLE_EQ(star.place.centre_y, 122.5);
  EXPECT_DOUBLE_EQ(star.place.width, 300);
  EXPECT_DOUBLE_EQ(star.place.height, 7.5);
  EXPECT_DOUBLE_EQ(star.revealed, 31.0 / 60);
  const auto& arrow = std::get<editor::ShapeLayer>(layers[1]);
  EXPECT_DOUBLE_EQ(arrow.place.width, 450);
  EXPECT_DOUBLE_EQ(arrow.place.height, 225);
  EXPECT_DOUBLE_EQ(arrow.place.centre_y, 750);
  EXPECT_DOUBLE_EQ(arrow.revealed, 1);
  EXPECT_EQ(std::get<editor::TextLayer>(layers[2]).item_id, "t");
  const auto last = editor::scene_at(document, 59, {});
  EXPECT_DOUBLE_EQ(std::get<editor::ShapeLayer>(last[0]).revealed, 1);
}

TEST(FirstFrame, IsWhereTheTransitionShowsTheClip) {
  for (const auto& [type, frame] :
       std::vector<std::pair<std::string, std::int64_t>>{{"dissolve", 143},
                                                         {"dip_to_black", 150},
                                                         {"dip_to_white", 150},
                                                         {"dip_to_color", 150},
                                                         {"glitch_cut", 150},
                                                         {"blur_dissolve", 143},
                                                         {"whip", 143},
                                                         {"flash", 143}}) {
    const auto document = two_clips("video", type);
    const auto& clips = *editor::clips_of(document.tracks[0]);
    EXPECT_EQ(editor::first_frame(clips, 0, 30, 34), 0);
    EXPECT_EQ(editor::first_frame(clips, 1, 30, 34), frame) << type;
  }
}

TEST(AudioPlan, OverlapsTheClipsOfACrossfade) {
  // 48,000 samples are 30 frames; the overlap is from frame 143 to frame 158.
  const editor::AudioPlan plan = editor::audio_plan(two_clips("audio", "crossfade"), kFacts);
  ASSERT_EQ(plan.entries.size(), 2U);
  const editor::AudioPlanEntry& out = plan.entries[0];
  const editor::AudioPlanEntry& in = plan.entries[1];
  EXPECT_EQ(out.start_sample, 0);
  EXPECT_EQ(out.source_start_sample, 0);
  EXPECT_EQ(out.length_samples, 252'800);
  EXPECT_EQ(in.start_sample, 228'800);
  EXPECT_EQ(in.source_start_sample, 480'000 - 11'200);
  EXPECT_EQ(in.length_samples, 480'000 - 228'800);
  EXPECT_NEAR(editor::gain_at(out, 228'800), 1, 1e-9);
  EXPECT_NEAR(editor::gain_at(out, 234'800), 0.75, 1e-9);
  EXPECT_NEAR(editor::gain_at(in, 6'000), 0.25, 1e-9);
  EXPECT_NEAR(editor::gain_at(in, 24'000), 1, 1e-9);
  EXPECT_FALSE(editor::is_unchanged(out));
  // Under a transition of the picture the sound changes at the cut.
  const editor::AudioPlan cut = editor::audio_plan(two_clips("video", "dissolve"), kFacts);
  EXPECT_EQ(cut.entries[0].length_samples, 240'000);
  EXPECT_EQ(cut.entries[1].start_sample, 240'000);
}

TEST(Shake, FollowsTheSourceTime) {
  for (const auto& [ms, x, y] : std::vector<std::tuple<double, double, double>>{
           {0, -0.244256, 0.327862}, {1000, 0.619621, 0.266223}, {1234, -0.738081, -0.587835}}) {
    const editor::Jolt jolt = editor::shake_at("a1", ms);
    EXPECT_NEAR(jolt.x, x, 1e-6) << ms;
    EXPECT_NEAR(jolt.y, y, 1e-6) << ms;
  }
}

TEST(Shake, MovesThePictureAndCoversTheEdges) {
  auto document = two_clips("video", "dissolve", 1000);
  auto& clips = *editor::clips_of(document.tracks[0]);
  clips[1].transition_in = std::optional<editor::TransitionIn>();
  clips[1].shake_percent = std::optional(editor::IntBetween<0, 100>(50));
  // The clip's first frame shows source time 1000.
  const auto layers = editor::scene_at(document, 150, kFacts);
  const editor::Placement place = std::get<editor::VideoLayer>(layers.at(0)).place;
  EXPECT_NEAR(place.width, 1920 * 1.04, 1e-6);
  EXPECT_NEAR(place.height, 1080 * 1.04, 1e-6);
  EXPECT_NEAR(place.centre_x, 960 + 0.619621 * 0.5 * 0.04 * 1920, 1e-3);
  EXPECT_NEAR(place.centre_y, 540 + 0.266223 * 0.5 * 0.04 * 1080, 1e-3);
  EXPECT_TRUE(editor::covers(place, 1920, 1080));
}

editor::Keyframe key(editor::Ms at, int value, const std::string& easing = "linear") {
  return {.at_ms = at, .value = value, .easing = editor::Easing::from_string(easing).value()};
}

TEST(ValueAt, FollowsTheEasing) {
  for (const auto& [easing, quarter] :
       std::vector<std::pair<std::string, double>>{{"linear", 25},
                                                   {"ease_in", 6.25},
                                                   {"ease_out", 43.75},
                                                   {"ease_in_out", 15.625},
                                                   {"hold", 0}}) {
    const std::vector<editor::Keyframe> keyframes = {key(1000, 0, easing), key(2000, 100)};
    const auto value = [&](double at) { return editor::value_at(keyframes, at, {0, 100}); };
    EXPECT_NEAR(value(1250), quarter, 1e-9) << easing;
    EXPECT_EQ(value(0), 0) << easing;
    EXPECT_EQ(value(1000), 0) << easing;
    EXPECT_EQ(value(2000), 100) << easing;
    EXPECT_EQ(value(9000), 100) << easing;
  }
}

/// Worked out from the formulas in plan 28 §4.2.
TEST(ValueAt, GoesBeyondTheKeyframesButNotTheLimits) {
  const auto half = [](const std::string& easing, int from, int to, editor::Limits limits) {
    return editor::value_at({key(0, from, easing), key(1000, to)}, 500, limits);
  };
  EXPECT_NEAR(half("overshoot", 0, 100, {-200, 200}), 108.77, 0.01);
  EXPECT_EQ(half("overshoot", 0, 100, {0, 100}), 100);
  EXPECT_EQ(half("overshoot", 100, 0, {0, 400}), 0);  // a volume never goes below 0
  EXPECT_NEAR(half("bounce", 0, 100, {0, 100}), 76.5625, 1e-9);
  // The middle of each of its four parts touches or falls short of the end.
  for (const auto& [at, part] :
       {std::pair(1500 / 2.75, 0.75), {2250 / 2.75, 0.9375}, {2625 / 2.75, 0.984375}}) {
    EXPECT_NEAR(editor::value_at({key(0, 0, "bounce"), key(1000, 100)}, at, {0, 100}), 100 * part,
                1e-9);
  }
  for (const char* easing : {"overshoot", "bounce"}) {
    EXPECT_NEAR(editor::value_at({key(0, 0, easing), key(1000, 100)}, 999.999, {0, 100}), 100,
                0.01);
  }
}

TEST(SceneAt, ChangesAmountsRotationAndColours) {
  auto document = two_clips("video", "dissolve");
  editor::Clip& clip = editor::clips_of(document.tracks[0])->at(0);
  editor::Effect blur{.type = editor::EffectType::make<"blur">()};
  editor::set_amount_keyframes(blur, {key(0, 0), key(1000, 100)});
  clip.effects = std::optional(std::vector{blur});
  for (const char* property : {"rotation_degrees", "brightness_percent", "contrast_percent",
                               "saturation_percent", "warmth_percent"}) {
    editor::set_keyframes(clip.animations, property, {key(0, 0), key(1000, 100)});
  }
  const auto layer = [&](std::int64_t frame) {
    return std::get<editor::VideoLayer>(editor::scene_at(document, frame, kFacts).at(0));
  };
  EXPECT_TRUE(layer(0).effects.empty());  // an amount of 0 costs nothing
  const editor::VideoLayer half = layer(15);
  ASSERT_EQ(half.effects.size(), 1U);
  EXPECT_NEAR(half.effects[0].values.amount, 50, 1e-9);
  EXPECT_NEAR(half.place.rotation, 50, 1e-9);
  for (const double value :
       {half.look.brightness, half.look.contrast, half.look.saturation, half.look.warmth}) {
    EXPECT_NEAR(value, 0.5, 1e-9);
  }
  EXPECT_NEAR(layer(1).effects.at(0).values.amount, 100 / 30.0, 1e-9);  // with decimals
}

TEST(SceneAt, GivesEachClipItsEffects) {
  // Clip A at half speed, and 15 frames of dissolve about the cut at 5 s.
  const auto document = parse(json::parse(R"({
    "settings": {"fps": 30},
    "tracks": [{"kind": "video", "id": "v", "name": "V", "clips": [
      {"id": "A", "asset_id": "a1", "timeline_start_ms": 0, "source_in_ms": 1000,
       "source_out_ms": 3500, "retime": {"speed_percent": 50, "duration_ms": 5000},
       "effects": [{"type": "blur", "amount_percent": 0}, {"type": "mirror"},
                   {"type": "glow", "enabled": false}, {"type": "wave"}]},
      {"id": "B", "asset_id": "a1", "timeline_start_ms": 5000, "source_in_ms": 10000,
       "source_out_ms": 15000, "effects": [{"type": "invert"}],
       "transition_in": {"type": "dissolve", "duration_ms": 500}}]}]})"));
  const auto types = [](const editor::SceneLayer& layer) {
    std::vector<std::string> names;
    for (const auto& effect : std::get<editor::VideoLayer>(layer).effects) {
      names.push_back(effect.kind->type);
    }
    return names;
  };
  const auto one = editor::scene_at(document, 60, kFacts);
  ASSERT_EQ(one.size(), 1U);
  EXPECT_EQ(types(one[0]), (std::vector<std::string>{"mirror", "wave"}));
  EXPECT_NEAR(std::get<editor::VideoLayer>(one[0]).source_ms, 2000, 1e-6);
  const auto both = editor::scene_at(document, 150, kFacts);
  ASSERT_EQ(both.size(), 2U);
  EXPECT_EQ(types(both[0]), (std::vector<std::string>{"mirror", "wave"}));
  EXPECT_EQ(types(both[1]), (std::vector<std::string>{"invert"}));
}

/// Times outside the file count as its ends, whose pictures are held there (plan 28 §4.1).
TEST(SceneAt, KnowsMasksOnlyWhereTheyWereSearched) {
  auto facts = kFacts;
  facts["a1"].duration_ms = 5000;
  const auto mask_at = [&](std::int64_t frame, std::size_t layer, editor::SearchedRange searched) {
    editor::Mask mask{.areas = {{.shape = editor::MaskShape::make<"rectangle">(),
                                 .places = {{.x = 250, .width = 500, .height = 1000}}}}};
    mask.searched = std::optional(searched);
    editor::Effect effect{.type = editor::EffectType::make<"invert">()};
    effect.mask = std::optional(mask);
    auto document = two_clips("video", "dissolve", 0);
    for (editor::Clip& clip : *editor::clips_of(document.tracks[0])) {
      clip.effects = std::optional(std::vector{effect});
    }
    const auto layers = editor::scene_at(document, frame, facts);
    return std::get<editor::VideoLayer>(layers.at(layer)).effects.at(0).mask;
  };
  const editor::SearchedRange first_second{0, 1000}, last_second{4000, 5000}, nowhere{0, 0};
  ASSERT_TRUE(mask_at(144, 1, first_second));  // 200 ms before the file begins
  EXPECT_EQ(mask_at(144, 1, first_second)->areas.at(0).x, 0.25);
  EXPECT_TRUE(mask_at(155, 0, last_second));  // after its end
  EXPECT_TRUE(mask_at(30, 0, first_second));  // both ends belong to it
  EXPECT_FALSE(mask_at(45, 0, first_second));
  EXPECT_FALSE(mask_at(144, 1, last_second));
  EXPECT_FALSE(mask_at(0, 0, nowhere));
}

TEST(SceneAt, KeepsTheOldClipBelowACroppedOne) {
  const auto opacity = [](bool cropped) {
    auto document = two_clips("video", "dissolve");
    if (cropped) {
      (*editor::clips_of(document.tracks[0]))[1].mask = std::optional(
          editor::Mask{.areas = {{.shape = editor::MaskShape::make<"ellipse">(), .places = {{}}}}});
    }
    const auto layers = editor::scene_at(document, 150, kFacts);
    return std::get<editor::VideoLayer>(layers.at(0)).place.opacity;
  };
  EXPECT_EQ(opacity(false), 1);
  EXPECT_EQ(opacity(true), 0.5);
}

TEST(Disabled, ClipsAreNeitherSeenNorHeard) {
  auto document = two_clips("video", "dissolve");
  auto& clips = *editor::clips_of(document.tracks[0]);
  ASSERT_EQ(editor::scene_at(document, 150, kFacts).size(), 2U);
  clips[1].disabled = true;
  // The first clip is seen alone until the cut: nothing dissolves into what is switched off.
  for (const auto& [frame, layers] : {std::pair(145, 1U), {149, 1U}, {150, 0U}, {200, 0U}}) {
    EXPECT_EQ(editor::scene_at(document, frame, kFacts).size(), layers) << frame;
  }
  const auto last = editor::scene_at(document, 149, kFacts);
  EXPECT_EQ(std::get<editor::VideoLayer>(last.at(0)).place.opacity, 1);

  auto sound = two_clips("audio", "crossfade");
  editor::clips_of(sound.tracks[0])->at(1).disabled = true;
  const editor::AudioPlan plan = editor::audio_plan(sound, kFacts);
  ASSERT_EQ(plan.entries.size(), 1U);
  EXPECT_EQ(plan.entries[0].clip_id, "A");
  EXPECT_EQ(plan.entries[0].length_samples, 5 * 48'000);  // no overlap either
}

TEST(SceneAt, AnimatesClipsAndTexts) {
  // At half speed, frame 60 (2 s) shows source time 2000: half of the way from 1000 to 3000.
  const auto document = parse(json::parse(R"({
    "settings": {"fps": 30},
    "tracks": [
      {"kind": "video", "id": "v", "name": "V", "clips": [
        {"id": "c", "asset_id": "a1", "timeline_start_ms": 0, "source_in_ms": 1000,
         "source_out_ms": 5000, "retime": {"speed_percent": 50, "duration_ms": 8000},
         "animations": [
           {"property": "scale_percent",
            "keyframes": [{"at_ms": 1000, "value": 100}, {"at_ms": 3000, "value": 151}]},
           {"property": "x_percent",
            "keyframes": [{"at_ms": 1000, "value": 0}, {"at_ms": 3000, "value": 50}]},
           {"property": "opacity_percent",
            "keyframes": [{"at_ms": 0, "value": 0}, {"at_ms": 4000, "value": 100}]}]}]},
      {"kind": "overlay", "id": "o", "name": "O", "items": [
        {"kind": "text", "id": "t", "text": "x", "timeline_start_ms": 1000, "duration_ms": 5000,
         "animations": [
           {"property": "opacity_percent",
            "keyframes": [{"at_ms": 0, "value": 0}, {"at_ms": 2000, "value": 100}]},
           {"property": "scale_percent",
            "keyframes": [{"at_ms": 0, "value": 50}, {"at_ms": 4000, "value": 150}]}]}]}]})"));
  const auto layers = editor::scene_at(document, 60, kFacts);
  ASSERT_EQ(layers.size(), 2U);
  const auto& place = std::get<editor::VideoLayer>(layers[0]).place;
  EXPECT_NEAR(place.width, 1920 * 1.255, 1e-6);
  EXPECT_NEAR(place.centre_x, 960 + 0.25 * 1920, 1e-6);
  EXPECT_NEAR(place.opacity, 0.5, 1e-9);
  const auto& text = std::get<editor::TextLayer>(layers[1]);
  EXPECT_NEAR(text.opacity, 0.5, 1e-9);
  EXPECT_NEAR(text.scale.value(), 0.75, 1e-9);
}

TEST(GainAt, MultipliesVolumeFadesAndCrossfade) {
  editor::AudioPlanEntry entry;
  entry.source_start_sample = 48'000;
  entry.length_samples = 48'000;
  entry.fade_in_samples = 4'800;
  entry.crossfade_out_samples = 24'000;
  entry.volume = {key(1000, 100), key(2000, 0)};
  EXPECT_NEAR(editor::gain_at(entry, 2'400), 0.95 * 0.5, 1e-9);
  EXPECT_NEAR(editor::gain_at(entry, 12'000), 0.75, 1e-9);
  EXPECT_NEAR(editor::gain_at(entry, 36'000), 0.25 * 0.5, 1e-9);
  EXPECT_FALSE(editor::is_unchanged(entry));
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
    const json gains = row.value("gains", json::object());
    for (const auto& [sample, gain] : gains.items()) {
      EXPECT_NEAR(editor::gain_at(plan.entries.at(0), std::stoll(sample)), gain, 1e-9) << sample;
    }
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

TEST(PlacementOf, PutsPicturesWhereThePropertiesSay) {
  for (const json& row : read_json(kCases / "placement.json")) {
    SCOPED_TRACE(row.at("name").get<std::string>());
    json clip = {{"id", "c"},
                 {"asset_id", "a"},
                 {"timeline_start_ms", 0},
                 {"source_in_ms", 0},
                 {"source_out_ms", 1000}};
    clip.update(row.at("clip"));
    const json track = {{"id", "t"}, {"kind", "video"}, {"name", "T"}, {"clips", {clip}}};
    const auto document = parse({{"settings", json::object()}, {"tracks", {track}}});
    const editor::Placement place =
        editor::placement_of(editor::clips_of(document.tracks[0])->front(), row.at("width"),
                             row.at("height"), row.at("canvas_width"), row.at("canvas_height"), 0);
    const json& e = row.at("expected");
    EXPECT_NEAR(place.centre_x, e.at("centre_x"), 1e-9);
    EXPECT_NEAR(place.centre_y, e.at("centre_y"), 1e-9);
    EXPECT_NEAR(place.width, e.at("width"), 1e-9);
    EXPECT_NEAR(place.height, e.at("height"), 1e-9);
    EXPECT_NEAR(place.rotation, e.at("rotation"), 1e-9);
    EXPECT_NEAR(place.opacity, e.at("opacity"), 1e-9);
    EXPECT_NEAR(place.left, e.at("left"), 1e-9);
    EXPECT_NEAR(place.top, e.at("top"), 1e-9);
    EXPECT_NEAR(place.across, e.at("across"), 1e-9);
    EXPECT_NEAR(place.down, e.at("down"), 1e-9);
    EXPECT_EQ(editor::covers(place, row.at("canvas_width"), row.at("canvas_height")),
              row.at("covers").get<bool>());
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

// --- texts (plan 23) ---

TEST(BreakLines, BreaksBeforeTheWordThatIsTooWide) {
  using Lines = std::vector<std::string>;
  const auto width = [](const std::string& line) {
    return 10.0 * static_cast<double>(line.size());
  };
  EXPECT_EQ(editor::break_lines("one two three four", 90, width),
            (Lines{"one two", "three", "four"}));
  EXPECT_EQ(editor::break_lines("a\nbb ccccccccccc", 50, width), (Lines{"a", "bb", "ccccccccccc"}));
}

TEST(TextLayout, AlignsMovesAndSpreadsLines) {
  const std::vector<editor::LineMetrics> lines = {{"wide", 300, 50, 10}, {"small", 100, 50, 10}};
  const auto layout = [&](const json& style) {
    return editor::text_layout(lines, 75, rfl::json::read<editor::TextStyle>(style.dump()).value(),
                               1920, 1080);
  };
  for (const auto& [align, x] : {std::pair("left", 810), {"center", 910}, {"right", 1010}}) {
    const auto box = layout({{"align", align}});
    EXPECT_DOUBLE_EQ(box.lines[0].x, 810) << align;
    EXPECT_DOUBLE_EQ(box.lines[1].x, x) << align;
  }
  const auto usual = layout(json::object());
  const auto moved = layout({{"x_percent", 10}, {"y_percent", -15}, {"rotation_degrees", 30}});
  EXPECT_DOUBLE_EQ(moved.lines[0].x, usual.lines[0].x + 192);
  EXPECT_DOUBLE_EQ(moved.lines[0].baseline, usual.lines[0].baseline - 162);
  EXPECT_DOUBLE_EQ(moved.rotation, 30);
  const auto loose = layout({{"line_spacing_percent", 200}});
  EXPECT_DOUBLE_EQ(loose.lines[1].baseline - loose.lines[0].baseline, 150);
}

editor::TextItem text_item(const std::string& text, editor::Ms duration, const json& style) {
  editor::TextItem item;
  item.text = text;
  item.duration_ms = duration;
  item.style = rfl::json::read<editor::TextStyle>(style.dump()).value();
  return item;
}

TEST(TextMotion, FollowsTheTable) {
  const auto at = [](const char* enter, const char* leave, int duration, double ms) {
    return editor::text_motion(
        text_item("aaaa bbb ccc", duration, {{"enter", enter}, {"leave", leave}}), ms);
  };
  EXPECT_DOUBLE_EQ(at("fade", "none", 1000, 125).opacity, 0.5);
  EXPECT_DOUBLE_EQ(at("fade", "fade", 300, 75).opacity, 0.5);
  EXPECT_DOUBLE_EQ(at("none", "fade", 1000, 875).opacity, 0.5);
  const auto rise = at("rise", "none", 1000, 125);
  EXPECT_DOUBLE_EQ(rise.rise, 0.0125);
  EXPECT_DOUBLE_EQ(rise.opacity, 0.5);
  const auto start = at("pop", "none", 1000, -3);  // the first frame can begin before the text
  EXPECT_NEAR(start.scale, 0.5, 1e-9);
  EXPECT_DOUBLE_EQ(start.opacity, 0);
  const auto end = at("pop", "none", 1000, 250);
  EXPECT_DOUBLE_EQ(end.scale, 1);
  EXPECT_DOUBLE_EQ(end.opacity, 1);
  EXPECT_EQ(at("type", "none", 1000, 200).letters, 5);
  EXPECT_EQ(at("type", "none", 1000, 0).letters, 1);
  EXPECT_EQ(at("type", "none", 1000, 900).letters, 10);
  EXPECT_FALSE(at("fade", "none", 1000, 200).letters);
  // Without times, three words share 600 ms.
  EXPECT_EQ(at("words", "none", 1000, 199).words, 1);
  EXPECT_EQ(at("words", "none", 1000, 201).words, 2);
  EXPECT_EQ(at("words", "none", 1000, 900).words, 3);
}

TEST(WordAt, IsTheLastOneThatHasBegun) {
  auto item = text_item("a b", 1000, {{"enter", "words"}});
  EXPECT_FALSE(editor::word_at(item, 500));
  item.words = std::optional(std::vector<editor::WordTime>{{100, 400}, {450, 600}});
  EXPECT_FALSE(editor::word_at(item, 99));
  EXPECT_EQ(editor::word_at(item, 420), 0);
  EXPECT_EQ(editor::word_at(item, 450), 1);
  EXPECT_EQ(editor::word_at(item, 900), 1);
  EXPECT_EQ(editor::text_motion(item, 420).words, 1);
  EXPECT_EQ(editor::text_motion(item, 450).words, 2);
}

TEST(SceneAt, HighlightsTheFirstWordFromTheFirstFrame) {
  json document = json::parse(R"({"settings": {"fps": 60}, "tracks": [
      {"kind": "video", "id": "v", "name": "V"},
      {"kind": "overlay", "id": "o", "name": "O", "items": [
        {"kind": "text", "id": "t", "text": "a b", "timeline_start_ms": 1340, "duration_ms": 1000,
         "words": [{"start_ms": 0, "end_ms": 300}, {"start_ms": 300, "end_ms": 600}],
         "style": {"highlight_color": "#FFD60A"}}]}]})");
  const auto word = [&](int frame) {  // frame 80 begins at 1333.3 ms
    return std::get<editor::TextLayer>(editor::scene_at(parse(document), frame, {}).at(0)).word;
  };
  EXPECT_EQ(word(80), 0);
  EXPECT_EQ(word(100), 1);
  document["tracks"][1]["items"][0]["style"] = json::object();
  EXPECT_FALSE(word(80));  // it doesn't look different
}

}  // namespace
