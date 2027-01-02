// Clips whose speed changes or whose time doesn't run forwards (plan 27 §4.9): the points, every
// operation on such clips, and which frame they show.
#include <gtest/gtest.h>

#include <algorithm>
#include <nlohmann/json.hpp>
#include <string>
#include <vector>

#include "document/animation.hpp"
#include "document/effects.hpp"
#include "document/invariants.hpp"
#include "document/notation.hpp"
#include "document/properties.hpp"
#include "document/time_map.hpp"
#include "footage/edit_issues.hpp"
#include "footage/footage.hpp"
#include "footage/search.hpp"
#include "operations/support/properties_view.hpp"
#include "playback/scene.hpp"
#include "support.hpp"
#include "timeline/drag.hpp"

namespace {

using editor::Clip;
using editor::Direction;
using editor::Ms;
using nlohmann::json;
using Pairs = std::vector<std::pair<Ms, Ms>>;

json source_clip(const std::string& id, Ms start, Ms in, Ms out) {
  return {{"id", id},
          {"asset_id", "a"},
          {"timeline_start_ms", start},
          {"source_in_ms", in},
          {"source_out_ms", out}};
}

/// A project at 60 fps with the clip c1, and the operations done to it.
class Edit {
 public:
  explicit Edit(Ms in = 0, Ms out = 1000) : Edit(json::array({source_clip("c1", 0, in, out)})) {}
  explicit Edit(const json& clips)
      : document_(parse({{"settings", {{"fps", 60}}},
                         {"tracks",
                          {{{"id", "main"}, {"kind", "video"}, {"name", "Main"}, {"clips", clips}},
                           {{"id", "sound"}, {"kind", "audio"}, {"name", "Sound"}}}}})),
        context_(make_context(json{{"a",
                                    {{"duration_ms", 120000},
                                     {"width", 1920},
                                     {"height", 1080},
                                     {"fps_num", 60},
                                     {"fps_den", 1},
                                     {"has_audio", true}}}})) {}

  Edit& run(const std::string& name, const json& params) {
    document_ = editor::apply_operation(document_, name, generic(params), context_).document;
    return *this;
  }
  /// `retime_clip` of c1.
  Edit& retime(const std::string& mode, json params = json::object(), const char* id = "c1") {
    params["clip_id"] = id;
    params["mode"] = mode;
    return run("retime_clip", params);
  }
  Edit& ramp(const Pairs& speeds) {
    json points = json::array();
    for (const auto& [at, speed] : speeds)
      points.push_back({{"at_ms", at}, {"speed_percent", speed}});
    return retime("ramp", {{"points", points}});
  }
  Edit& freeze(Ms at, Ms hold) { return retime("freeze", {{"at_ms", at}, {"hold_ms", hold}}); }
  Edit& speed(int percent) {
    return run("set_clip_properties", {{"clip_ids", {"c1"}}, {"speed_percent", percent}});
  }
  Edit& trim(json params) {
    params["clip_id"] = "c1";
    return run("trim_clip", params);
  }
  Edit& split(Ms at, const char* id = "c1") {
    return run("split_clip", {{"clip_id", id}, {"at_ms", at}});
  }
  /// The rule that refuses it.
  std::string refused(const std::string& name, const json& params) {
    try {
      editor::apply_operation(document_, name, generic(params), context_);
    } catch (const editor::OperationError& error) {
      return error.rule;
    }
    return "accepted";
  }

  const std::vector<Clip>& clips() const { return *editor::clips_of(document_.tracks.front()); }
  const Clip& clip(std::size_t i = 0) const { return clips().at(i); }
  const editor::ProjectDocument& document() const { return document_; }
  const editor::EditContext& context() const { return context_; }

 private:
  editor::ProjectDocument document_;
  editor::EditContext context_;
};

/// "0>0 1000>1000! 1001>0", `!` for a jump; "-" without points.
std::string points(const Clip& clip) {
  if (!editor::has_time_map(clip)) return "-";
  std::string text;
  const auto lines = editor::lines_of(clip);
  for (const auto& line : lines) {
    text += std::to_string(line.at_ms) + ">" + std::to_string(line.source_ms) +
            (line.jump ? "! " : " ");
  }
  return text + std::to_string(lines.back().end_ms) + ">" +
         std::to_string(lines.back().source_end_ms);
}

editor::SourceFacts file_at(int fps) {
  return {.rate = {fps, 1}, .frame_count = 100'000, .width = 64, .height = 64, .has_video = true};
}

/// The file's frames from project frame `first` to `last`.
std::vector<std::int64_t> frames(const Clip& clip, std::int64_t first, std::int64_t last,
                                 int fps = 60) {
  std::vector<std::int64_t> shown;
  for (std::int64_t i = first; i <= last; ++i) {
    shown.push_back(editor::source_frame(clip, i, 60, file_at(fps)));
  }
  return shown;
}

TEST(Retime, MakesRamps) {
  const Clip whole = Edit().ramp({{0, 100}, {1000, 300}}).clip();
  EXPECT_EQ(editor::duration_ms(whole), 500);
  EXPECT_EQ(editor::source_at(whole, 250), 375);
  EXPECT_EQ(editor::direction(whole), Direction::forwards);

  const Clip half = Edit().ramp({{0, 100}, {500, 300}}).clip();
  EXPECT_EQ(editor::duration_ms(half), 417);
  EXPECT_EQ(editor::source_at(half, 250), 500);

  // The shortest possible at 60 fps, with no two points at one ms.
  const Clip shortest = Edit(0, 34).ramp({{0, 100}, {34, 300}}).clip();
  EXPECT_EQ(editor::duration_ms(shortest), 17);
  EXPECT_EQ(Edit(0, 20).refused("retime_clip", {{"clip_id", "c1"},
                                                {"mode", "ramp"},
                                                {"points",
                                                 {{{"at_ms", 0}, {"speed_percent", 100}},
                                                  {{"at_ms", 20}, {"speed_percent", 300}}}}}),
            "too_short");
}

TEST(Retime, TurnsClipsAround) {
  const Clip once = Edit().retime("reverse").clip();
  EXPECT_EQ(points(once), "0>1000 1000>0");
  EXPECT_EQ(editor::source_at(once, 200), 800);
  EXPECT_EQ(editor::timeline_at(once, 800), 200);
  EXPECT_EQ(editor::direction(once), Direction::backwards);
  EXPECT_FALSE(Edit().retime("reverse").retime("reverse").clip().retime.value());

  // A constant speed comes back exactly, though several have the same rounded length.
  for (const auto& [out, speed, length] :
       std::vector<std::array<Ms, 3>>{{1000, 200, 500}, {1001, 300, 334}, {1000, 1600, 63}}) {
    Edit edit(0, out);
    edit.speed(static_cast<int>(speed));
    EXPECT_EQ(editor::duration_ms(edit.clip()), length);
    edit.retime("reverse");
    EXPECT_EQ(points(edit.clip()),
              "0>" + std::to_string(out) + " " + std::to_string(length) + ">0");
    EXPECT_EQ(editor::speed_percent(edit.clip()), speed);
    edit.retime("reverse");
    EXPECT_EQ(points(edit.clip()), "-");
    EXPECT_EQ(editor::speed_percent(edit.clip()), speed);
  }
}

TEST(Retime, FreezesAPicture) {
  Edit edit;
  edit.freeze(400, 500);
  EXPECT_EQ(points(edit.clip()), "0>0 400>400 900>400 1500>1000");
  EXPECT_EQ(editor::direction(edit.clip()), Direction::mixed);
  EXPECT_EQ(points(Edit().freeze(1000, 2000).clip()), "0>0 1000>1000 3000>1000");

  const Clip piece = editor::piece(edit.clip(), 450, 850);
  EXPECT_EQ(points(piece), "0>400 400>400");
  EXPECT_EQ(piece.source_out_ms - piece.source_in_ms, 1);
  const Clip again = editor::piece(piece, 450 + 100, 450 + 300);
  EXPECT_EQ(points(again), "0>400 200>400");
  EXPECT_EQ(again.source_out_ms - again.source_in_ms, 1);

  Edit at_start = edit;
  at_start.split(400);
  EXPECT_EQ(points(at_start.clip(0)), "-");
  EXPECT_FALSE(at_start.clip(0).retime.value());
  Edit within = edit;
  within.split(600);
  EXPECT_EQ(points(within.clip(0)), "0>0 400>400 600>400");
  EXPECT_EQ(points(within.clip(1)), "0>400 300>400 900>1000");
}

TEST(Retime, RepeatsAndTurnsBack) {
  const Clip back = Edit().retime("boomerang").clip();
  EXPECT_EQ(editor::duration_ms(back), 2000);
  EXPECT_EQ(editor::source_at(back, 1500), 500);

  Edit loop;
  loop.retime("loop", {{"times", 2}});
  EXPECT_EQ(points(loop.clip()), "0>0 1000>1000! 1001>0 2001>1000");
  EXPECT_EQ(editor::source_at(loop.clip(), 1501), 500);
  Edit halves = loop;
  halves.split(1000);
  EXPECT_FALSE(halves.clip(0).retime.value());
  EXPECT_EQ(points(halves.clip(1)), "0>0 1001>1000");
  EXPECT_EQ(editor::direction(halves.clip(1)), Direction::forwards);
  loop.trim({{"new_end_ms", 1500}});
  EXPECT_EQ(editor::duration_ms(loop.clip()), 1500);
  EXPECT_EQ(editor::source_at(loop.clip(), 1500), 499);

  // A slow short round jumps back by only 10 ms.
  Edit slow(0, 10);
  slow.speed(25).retime("loop", {{"times", 2}});
  EXPECT_EQ(points(slow.clip()), "0>0 40>10! 41>0 81>10");
  for (const auto& [ms, round] : std::vector<std::pair<Ms, int>>{{39, 0}, {40, 1}, {80, 1}}) {
    EXPECT_EQ(editor::motion_at(slow.clip(), ms, 1000).round, round) << ms;
  }
  Edit turned = slow;
  EXPECT_EQ(points(turned.retime("reverse").clip()), "0>10 40>0! 41>10 81>0");
  EXPECT_EQ(points(slow.trim({{"new_end_ms", 41}}).clip()), "0>0 41>10");

  EXPECT_EQ(Edit(0, 1000)
                .ramp({{0, 100}, {1000, 300}})
                .retime("loop", {{"times", 20}})
                .refused("retime_clip", {{"clip_id", "c1"}, {"mode", "loop"}, {"times", 20}}),
            "too_many_points");
}

TEST(Retime, FitsALengthExactly) {
  const Clip whole = Edit().retime("fit", {{"duration_ms", 400}}).clip();
  EXPECT_EQ(points(whole), "-");
  EXPECT_EQ(editor::speed_percent(whole), 250);
  const Clip odd = Edit(0, 60000).retime("fit", {{"duration_ms", 41000}}).clip();
  EXPECT_EQ(points(odd), "0>0 41000>60000");
  EXPECT_EQ(editor::constant_speed(odd), 146);
  const json impossible = {{"clip_id", "c1"}, {"mode", "fit"}, {"duration_ms", 62}};
  EXPECT_EQ(Edit().refused("retime_clip", impossible), "speed_not_possible");
  EXPECT_FALSE(Edit().retime("boomerang").retime("normal").clip().retime.value());
  EXPECT_FALSE(Edit().retime("reverse").speed(100).clip().retime.value());
}

TEST(Retime, SaysWhatIsHeard) {
  const auto turned = [](Ms out, int speed) {
    Edit edit(0, out);
    return editor::is_silent(edit.speed(speed).retime("reverse").clip());
  };
  EXPECT_FALSE(turned(1001, 400));
  EXPECT_FALSE(turned(999, 400));
  EXPECT_FALSE(turned(1000, 25));
  EXPECT_TRUE(turned(1000, 401));
  EXPECT_TRUE(turned(1000, 24));
  const auto fitted = [](Ms length) {
    return editor::is_silent(Edit(0, 10000).retime("fit", {{"duration_ms", length}}).clip());
  };
  EXPECT_TRUE(fitted(2494));
  EXPECT_FALSE(fitted(2501));

  // At one constant speed they only come sooner or later.
  EXPECT_TRUE(editor::words_are_heard(Edit().speed(400).clip()));
  EXPECT_FALSE(editor::words_are_heard(Edit().speed(401).clip()));
  EXPECT_TRUE(editor::words_are_heard(Edit().freeze(400, 500).clip()));
  EXPECT_TRUE(editor::words_are_heard(Edit().ramp({{0, 100}, {1000, 300}}).clip()));
  EXPECT_FALSE(editor::words_are_heard(Edit().ramp({{0, 100}, {1000, 900}}).clip()));
  EXPECT_FALSE(editor::words_are_heard(Edit().retime("reverse").clip()));
  EXPECT_FALSE(editor::words_are_heard(Edit().retime("loop", {{"times", 2}}).clip()));
  const Clip still = editor::piece(Edit().freeze(400, 500).clip(), 450, 850);
  EXPECT_FALSE(editor::words_are_heard(still));
  EXPECT_TRUE(editor::is_silent(still));
}

TEST(Retime, FindsWhereAPartIsSeenFirst) {
  const auto clip = [](const json& points, Ms length) {
    json made = source_clip("c1", 0, 0, 1000);
    made["retime"] = {{"speed_percent", 100}, {"duration_ms", length}, {"points", points}};
    const Edit edit(json::array({made}));
    editor::validate_document(edit.document(), edit.context().assets);
    return edit.clip();
  };
  const auto point = [](Ms at, Ms source, bool jump = false) {
    json made = {{"at_ms", at}, {"source_ms", source}};
    if (jump) made["jump"] = true;
    return made;
  };
  const auto range = [](const Clip& c, Ms from, Ms to) {
    return editor::timeline_range(c, from, to).value_or(std::pair<Ms, Ms>(-1, -1));
  };
  using Range = std::pair<Ms, Ms>;
  const Clip turning = clip({point(0, 600), point(400, 1000), point(1400, 0)}, 1400);
  EXPECT_EQ(range(turning, 500, 700), Range(0, 100));
  EXPECT_EQ(range(turning, 0, 600), Range(800, 1400));
  const Clip jumping =
      clip({point(0, 500), point(500, 1000, true), point(501, 0), point(1501, 1000)}, 1501);
  EXPECT_EQ(range(jumping, 200, 300), Range(701, 801));
  EXPECT_EQ(editor::timeline_at(jumping, 200), 701);
  const Clip frozen = Edit().freeze(400, 500).clip();
  EXPECT_EQ(range(frozen, 0, 400), Range(0, 400));
  EXPECT_EQ(range(frozen, 400, 1000), Range(400, 1500));
  EXPECT_EQ(range(frozen, 2000, 3000), Range(-1, -1));
}

TEST(Retime, RefusesBrokenPoints) {
  const auto check = [](const json& points, Ms length, int speed = 100) {
    json made = source_clip("c1", 0, 0, 1000);
    made["retime"] = {{"speed_percent", speed}, {"duration_ms", length}, {"points", points}};
    const Edit edit(json::array({made}));
    editor::validate_document(edit.document(), edit.context().assets);
  };
  const auto point = [](Ms at, Ms source) { return json{{"at_ms", at}, {"source_ms", source}}; };
  check({point(0, 1000), point(500, 0)}, 500, 200);
  const auto jump = [&](Ms at, Ms source) {
    json made = point(at, source);
    made["jump"] = true;
    return made;
  };
  const std::vector<std::tuple<json, Ms, int>> broken = {
      {json::array({point(0, 0)}), 0, 100},
      {{point(5, 0), point(1000, 1000)}, 1000, 100},
      {{point(0, 0), point(900, 1000)}, 1000, 100},
      {{point(0, 0), point(500, 500), point(500, 600), point(1000, 1000)}, 1000, 100},
      {{point(0, 0), point(1000, 900)}, 1000, 100},
      {{point(0, 0), jump(1000, 1000)}, 1000, 100},
      {{point(0, 0), jump(500, 1000), point(600, 0), point(1000, 400)}, 1000, 100},
      {{point(0, 0), point(500, 1000)}, 500, 200},      // forwards needs no points
      {{point(0, 1000), point(600, 0)}, 600, 200},      // another speed
      {{point(0, 500), point(1000, 500)}, 1000, 100}};  // a freeze has a range of 1 ms
  for (const auto& [points, length, speed] : broken) {
    EXPECT_THROW(check(points, length, speed), editor::InvariantViolation) << points;
  }
}

TEST(Retime, TrimsByTheTimeline) {
  const Clip ramp = Edit().ramp({{0, 100}, {1000, 300}}).trim({{"new_end_ms", 250}}).clip();
  EXPECT_EQ(editor::duration_ms(ramp), 250);
  EXPECT_EQ(ramp.source_in_ms, 0);
  EXPECT_EQ(ramp.source_out_ms, 375);
  const Clip end = Edit().retime("reverse").trim({{"new_end_ms", 600}}).clip();
  EXPECT_EQ(points(end), "0>1000 600>400");
  EXPECT_EQ(end.source_in_ms, 400);
  const Clip start = Edit().retime("reverse").trim({{"new_start_ms", 300}}).clip();
  EXPECT_EQ(points(start), "0>700 700>0");
  EXPECT_EQ(start.timeline_start_ms, 0);
  // For ordinary clips too.
  const Clip plain = Edit().trim({{"new_start_ms", 300}, {"new_end_ms", 900}}).clip();
  EXPECT_EQ(plain.source_in_ms, 300);
  EXPECT_EQ(plain.source_out_ms, 900);

  Edit reversed;
  reversed.retime("reverse");
  const auto refused = [&](Edit& edit, json params) {
    params["clip_id"] = "c1";
    return edit.refused("trim_clip", params);
  };
  EXPECT_EQ(refused(reversed, {{"source_in_ms", 100}}), "time_map_fixed");
  EXPECT_EQ(refused(reversed, {{"new_end_ms", 1100}}), "time_map_fixed");
  EXPECT_EQ(refused(reversed, {{"new_end_ms", 1000}}), "nothing_to_change");
  Edit ordinary;
  EXPECT_EQ(refused(ordinary, {{"new_end_ms", 1100}}), "outside_clip");
  EXPECT_EQ(refused(ordinary, {{"new_end_ms", 900}, {"source_in_ms", 5}}), "params_invalid");
  EXPECT_EQ(refused(ordinary, {{"new_end_ms", 5}}), "too_short");
}

TEST(Retime, OtherEditsKnowWhatTheyCannotDo) {
  Edit edit(json::array({source_clip("c0", 0, 0, 1000), source_clip("c1", 1000, 0, 1000)}));
  edit.retime("reverse");
  const auto moved = [](const char* mode, Ms by) {
    return json{{"clip_id", "c1"}, {"mode", mode}, {"by_ms", by}};
  };
  EXPECT_EQ(edit.refused("roll_slip_slide", moved("slip", 100)), "time_map_fixed");
  EXPECT_EQ(edit.refused("roll_slip_slide", moved("roll", -100)), "time_map_fixed");
  EXPECT_EQ(edit.refused("roll_slip_slide", moved("roll", 990)), "too_short");
  EXPECT_EQ(edit.refused("join_clips", {{"clip_ids", {"c1"}}}), "time_map_fixed");
  EXPECT_EQ(edit.refused("replace_clip", {{"clip_id", "c1"}, {"asset_id", "a"}}), "time_map_fixed");
  const Clip rolled = Edit(edit).run("roll_slip_slide", moved("roll", 200)).clip(1);
  EXPECT_EQ(points(rolled), "0>800 800>0");
  EXPECT_EQ(rolled.timeline_start_ms, 1200);

  const auto retime = [&](json params) {
    params["clip_id"] = "c1";
    return edit.refused("retime_clip", params);
  };
  EXPECT_EQ(retime({{"mode", "ramp"},
                    {"points",
                     {{{"at_ms", 1000}, {"speed_percent", 100}},
                      {{"at_ms", 1500}, {"speed_percent", 50}}}}}),
            "time_map_fixed");
  EXPECT_EQ(retime({{"mode", "freeze"}, {"at_ms", 500}, {"hold_ms", 500}}), "outside_clip");
  EXPECT_EQ(retime({{"mode", "freeze"}, {"at_ms", 1500}, {"hold_ms", 5}}), "too_short");
  EXPECT_EQ(retime({{"mode", "freeze"}, {"at_ms", 1500}}), "params_invalid");
  EXPECT_EQ(retime({{"mode", "reverse"}, {"times", 2}}), "params_invalid");
  EXPECT_EQ(edit.refused("retime_clip", {{"clip_id", "c0"}, {"mode", "normal"}}),
            "nothing_to_change");
  EXPECT_EQ(edit.refused("retime_clip",
                         {{"clip_id", "c0"}, {"mode", "loop"}, {"times", 2}, {"ripple", false}}),
            "overlap");
  // What comes later follows.
  edit.retime("loop", {{"times", 2}}, "c0");
  EXPECT_EQ(edit.clip(1).timeline_start_ms, 2001);

  Edit frozen;
  frozen.freeze(1000, 500).split(1200);
  const json normal = {{"clip_id", "n1"}, {"mode", "normal"}};
  EXPECT_EQ(frozen.refused("retime_clip", normal), "time_map_fixed");
}

TEST(Retime, KeyframesOfAClipThatRunsBackwards) {
  Edit edit;
  edit.retime("reverse");
  const auto set = [](const std::vector<json>& keyframes, const char* mode) {
    return json{
        {"item_id", "c1"}, {"property", "scale_percent"}, {"keyframes", keyframes}, {"mode", mode}};
  };
  const auto at = [](Ms ms, int value, const char* easing) {
    return json{{"at_ms", ms}, {"value", value}, {"easing", easing}};
  };
  const auto stored = [](const Clip& clip) {
    std::vector<std::tuple<Ms, int, std::string>> all;
    for (const auto& k : *editor::keyframes_of(clip, "scale_percent")) {
      all.emplace_back(k.at_ms, k.value, k.easing.value().name());
    }
    return all;
  };
  using Stored = std::vector<std::tuple<Ms, int, std::string>>;
  const auto view = [](const Clip& clip) {
    return to_json(rfl::Generic(*editor::properties_view(clip, std::nullopt)))
        .at("keyframes")
        .at("scale_percent")
        .at("keyframes");
  };
  edit.run("set_keyframes", set({at(200, 100, "ease_in"), at(800, 150, "linear")}, "replace"));
  EXPECT_EQ(stored(edit.clip()), (Stored{{200, 150, "ease_out"}, {800, 100, "linear"}}));
  EXPECT_DOUBLE_EQ(editor::value_at(edit.clip(), "scale_percent", 500, 0), 112.5);
  EXPECT_EQ(view(edit.clip()), json({at(200, 100, "ease_in"), at(800, 150, "linear")}));
  edit.run("set_keyframes", set({at(400, 120, "ease_out")}, "add"));
  EXPECT_EQ(view(edit.clip()),
            json({at(200, 100, "ease_in"), at(400, 120, "ease_out"), at(800, 150, "linear")}));
  EXPECT_EQ(edit.refused("set_keyframes", set({at(300, 120, "hold")}, "add")),
            "easing_not_possible");

  json made = source_clip("c1", 0, 0, 300);
  made["animations"] = json::array({{{"property", "scale_percent"},
                                     {"keyframes",
                                      {at(0, 10, "ease_in"), at(100, 20, "hold"),
                                       at(200, 30, "ease_out"), at(300, 40, "linear")}}}});
  Edit mixed(json::array({made}));
  mixed.retime("reverse");
  const Stored before = stored(mixed.clip());
  const std::vector<json> shown = {at(0, 40, "ease_in"), at(100, 30, "hold"),
                                   at(200, 20, "ease_out"), at(300, 10, "linear")};
  EXPECT_EQ(view(mixed.clip()), json(shown));
  EXPECT_EQ(stored(Edit(mixed).run("set_keyframes", set(shown, "replace")).clip()), before);
  const Clip divided = Edit(mixed).run("set_keyframes", set({at(250, 15, "linear")}, "add")).clip();
  EXPECT_EQ(view(divided), json({at(0, 40, "ease_in"), at(100, 30, "hold"), at(200, 20, "ease_out"),
                                 at(250, 15, "linear"), at(300, 10, "linear")}));
  EXPECT_EQ(mixed.refused("set_keyframes", set({at(0, 40, "hold")}, "add")), "easing_not_possible");

  Edit loop;
  loop.run("set_keyframes", set({at(200, 100, "linear")}, "replace"))
      .retime("loop", {{"times", 2}});
  EXPECT_EQ(loop.refused("set_keyframes", set({at(0, 40, "linear")}, "add")),
            "keyframes_need_one_direction");
  EXPECT_EQ(
      to_json(rfl::Generic(*editor::properties_view(loop.clip(), std::nullopt))).at("keyframes"),
      "follow the source");
  loop.run("set_keyframes", set({}, "replace"));
  EXPECT_FALSE(loop.clip().animations.value());
}

TEST(Retime, OvershootAndBounceHaveNoMirrorImage) {
  Edit edit;
  edit.retime("reverse");
  for (const char* easing : {"overshoot", "bounce"}) {
    EXPECT_EQ(edit.refused("set_keyframes",
                           {{"item_id", "c1"},
                            {"property", "scale_percent"},
                            {"keyframes", {{{"at_ms", 0}, {"value", 50}, {"easing", easing}}}}}),
              "easing_not_possible");
  }
}

TEST(Retime, EffectsAndMasksOfAClipThatRunsBackwards) {
  Edit edit;
  edit.run("set_effects", {{"clip_ids", {"c1"}}, {"effects", {{{"type", "blur"}}}}});
  Edit loop = edit;
  edit.retime("reverse");
  const json keyframes = {{{"at_ms", 200}, {"value", 10}, {"easing", "ease_in"}},
                          {{"at_ms", 800}, {"value", 60}, {"easing", "linear"}}};
  const json amount = {{"item_id", "c1"},
                       {"property", "effect_amount"},
                       {"effect", "blur"},
                       {"keyframes", keyframes}};
  const auto place = [](Ms at, int x) {
    return json{{"at_ms", at},
                {"x_percent", x},
                {"y_percent", 50},
                {"width_percent", 20},
                {"height_percent", 20}};
  };
  const json mask = {
      {"clip_ids", {"c1"}},
      {"mask", {{"areas", {{{"shape", "ellipse"}, {"places", {place(0, 20), place(1000, 80)}}}}}}}};
  edit.run("set_keyframes", amount).run("set_mask", mask);

  const editor::Effect blur = editor::effects_of(edit.clip()).at(0);
  const auto& stored = editor::amount_keyframes(blur);
  ASSERT_EQ(stored.size(), 2U);
  EXPECT_EQ(stored[0].at_ms, 200);  // shown at 800
  EXPECT_EQ(stored[0].value, 60);
  const auto& places = edit.clip().mask.value()->areas.at(0).places;
  ASSERT_EQ(places.size(), 2U);
  EXPECT_EQ(places[0].at_ms, 0);  // the end of the clip
  EXPECT_EQ(places[0].x, 800);
  EXPECT_EQ(places[1].x, 200);

  const json view = to_json(rfl::Generic(*editor::properties_view(edit.clip(), std::nullopt)));
  EXPECT_EQ(view.at("effects").at(0).at("amount_percent").at("keyframes"), keyframes);
  const json shown = view.at("mask").at("areas").at(0).at("places");
  EXPECT_EQ(shown.at(0).at("at_ms"), 0);
  EXPECT_EQ(shown.at(0).at("x_percent"), 20);

  // The frame in the middle of the clip has the middle place.
  const auto layers =
      editor::scene_at(edit.document(), 30, editor::facts_of(edit.context().assets));
  const auto& layer = std::get<editor::VideoLayer>(layers.at(0));
  EXPECT_TRUE(layer.backwards);
  EXPECT_TRUE(layer.mask);
  EXPECT_EQ(layer.effects.size(), 1U);

  loop.retime("loop", {{"times", 2}});
  EXPECT_EQ(loop.refused("set_keyframes", amount), "keyframes_need_one_direction");
  EXPECT_EQ(loop.refused("set_mask", mask), "keyframes_need_one_direction");
}

TEST(Retime, CopiesKeyframesBetweenClipsOfOneDirection) {
  json first = source_clip("c1", 0, 0, 1000);
  first["animations"] = json::array(
      {{{"property", "scale_percent"},
        {"keyframes", {{{"at_ms", 800}, {"value", 10}}, {{"at_ms", 1000}, {"value", 20}}}}}});
  Edit edit(json::array({first, source_clip("c2", 1000, 0, 500)}));
  const json copy = {{"from_clip_id", "c1"}, {"clip_ids", {"c2"}}, {"parts", {"animation"}}};
  edit.retime("reverse");
  EXPECT_EQ(edit.refused("copy_properties", copy), "keyframes_need_one_direction");
  edit.retime("reverse", json::object(), "c2").run("copy_properties", copy);
  const auto& copied = *editor::keyframes_of(edit.clip(1), "scale_percent");
  ASSERT_EQ(copied.size(), 2U);
  EXPECT_EQ(copied[0].at_ms, 300);
  EXPECT_EQ(copied[1].at_ms, 500);
  edit.retime("loop", {{"times", 2}}, "c2");
  EXPECT_EQ(edit.refused("copy_properties", copy), "keyframes_need_one_direction");

  // The same for the keyframes of an effect.
  Edit blurred(json::array({source_clip("c1", 0, 0, 1000), source_clip("c2", 1000, 0, 500)}));
  const json effects = {{"from_clip_id", "c1"}, {"clip_ids", {"c2"}}, {"parts", {"effects"}}};
  blurred.retime("reverse")
      .run("set_effects", {{"clip_ids", {"c1"}}, {"effects", {{{"type", "blur"}}}}})
      .run("set_keyframes", {{"item_id", "c1"},
                             {"property", "effect_amount"},
                             {"effect", "blur"},
                             {"keyframes", {{{"at_ms", 200}, {"value", 10}}}}});
  EXPECT_EQ(blurred.refused("copy_properties", effects), "keyframes_need_one_direction");
  blurred.retime("reverse", json::object(), "c2").run("copy_properties", effects);
  EXPECT_EQ(editor::amount_keyframes(editor::effects_of(blurred.clip(1)).at(0)).at(0).at_ms, 300);
}

using Frames = std::vector<std::int64_t>;

TEST(Retime, ShowsTheRightFrames) {
  const auto all = frames(Edit().retime("reverse").clip(), 0, 59);
  for (std::int64_t i = 0; i < 60; ++i) EXPECT_EQ(all[static_cast<std::size_t>(i)], 59 - i);
  EXPECT_EQ(frames(Edit().retime("boomerang").clip(), 58, 61), (Frames{58, 59, 59, 58}));
  const Clip frozen = Edit().freeze(1000, 2000).clip();
  EXPECT_EQ(frames(frozen, 60, 179), Frames(120, 59));
  EXPECT_EQ(frames(frozen, 180, 200), Frames(21, 59));  // in a dissolve after its end
  EXPECT_EQ(frames(Edit().retime("loop", {{"times", 2}}).clip(), 59, 60), (Frames{59, 0}));
  // The jump from 1050 to 1051 ms contains the time of frame 63.
  const Clip odd = Edit(0, 1050).retime("loop", {{"times", 2}}).clip();
  EXPECT_EQ(frames(odd, 62, 63), (Frames{62, 0}));

  const Clip later = Edit(1000, 2000).retime("reverse").clip();
  EXPECT_EQ(frames(later, 59, 59, 25), Frames{25});
  EXPECT_EQ(frames(later, 59, 59, 24), Frames{24});
  const Clip slow = Edit(1000, 2000).speed(10).retime("reverse").clip();
  EXPECT_EQ(frames(slow, 599, 599), Frames{60});
  const Clip slow_frozen = Edit(1000, 2000).speed(10).retime("reverse").freeze(10000, 2000).clip();
  EXPECT_EQ(frames(slow_frozen, 600, 719), Frames(120, 60));
  const Clip fast = Edit(0, 10007).speed(1600).retime("reverse").clip();
  EXPECT_EQ(editor::motion_at(fast, 30, 60).round, 0);
  EXPECT_TRUE(editor::motion_at(fast, 30, 60).backwards);

  EXPECT_EQ(frames(Edit().freeze(400, 500).clip(), 24, 53), Frames(30, 24));
  const auto split = [](Edit edit, Ms at) { return edit.split(at).clips(); };
  const auto halves = split(Edit().freeze(400, 500), 600);
  EXPECT_EQ(frames(halves[0], 35, 35), Frames{23});
  EXPECT_EQ(frames(halves[1], 36, 36), Frames{24});
  EXPECT_EQ(frames(editor::piece(halves[1], 650, 800), 40, 41), (Frames{24, 24}));
  const auto turned = split(Edit().retime("reverse").freeze(500, 500), 700);
  EXPECT_EQ(frames(turned[0], 41, 41), Frames{30});
  EXPECT_EQ(frames(turned[1], 42, 42), Frames{29});
  const auto ends = split(Edit().freeze(1000, 2000), 2000);
  EXPECT_EQ(ends[1].source_in_ms, 999);
  EXPECT_EQ(ends[1].source_out_ms, 1000);
  EXPECT_EQ(frames(ends[0], 119, 119), Frames{59});
  EXPECT_EQ(frames(ends[1], 120, 121), (Frames{59, 59}));
}

TEST(Retime, KnowsHowItPlaysNow) {
  const Clip ramp = Edit().freeze(0, 500).clip();
  EXPECT_EQ(editor::motion_at(ramp, 10, 60).speed_percent, 100);  // of what follows the freeze
  const Clip back = Edit().speed(200).retime("boomerang").clip();
  EXPECT_FALSE(editor::motion_at(back, 20, 60).backwards);
  EXPECT_TRUE(editor::motion_at(back, 40, 60).backwards);
  EXPECT_EQ(editor::motion_at(back, 40, 60).speed_percent, 200);
  const Clip loop = Edit().retime("loop", {{"times", 3}}).clip();
  EXPECT_EQ(editor::next_round(loop, 0, 60), 60);
  EXPECT_EQ(editor::next_round(loop, 60, 60), 121);
  EXPECT_EQ(editor::next_round(loop, 130, 60), std::nullopt);
}

TEST(Retime, MapsFootage) {
  editor::Sentence said{.start_ms = 100, .end_ms = 900, .text = "one two"};
  said.words = {{100, 300, " one"}, {600, 900, " two"}};
  editor::FootageLayers layers;
  layers.transcript = {.status = editor::LayerStatus::ready,
                       .data = editor::TranscriptData{.language = "en", .sentences = {said}}};
  editor::ShotsData shots;
  for (const auto& [start, end] : Pairs{{0, 300}, {300, 700}, {700, 2000}}) {
    shots.items.push_back({.start_ms = start, .end_ms = end, .caption = std::nullopt});
  }
  layers.shots = {.status = editor::LayerStatus::ready, .data = shots};
  const editor::FootageIndexes indexes = {{"a", {"a.mp4", layers}}};
  const auto mapped = [&](const Edit& edit) {
    return editor::map_to_timeline(edit.document().tracks.front(), indexes);
  };
  const auto words = mapped(Edit().freeze(400, 500)).words();
  ASSERT_EQ(words.size(), 2U);
  EXPECT_EQ(words[0].start_ms, 100);
  EXPECT_EQ(words[1].start_ms, 1100);
  const auto reversed = mapped(Edit().retime("reverse"));
  EXPECT_TRUE(reversed.words().empty());
  ASSERT_EQ(reversed.shots.size(), 3U);
  EXPECT_EQ(reversed.shots[0].start_ms, 0);
  EXPECT_EQ(reversed.shots[0].end_ms, 300);
  EXPECT_EQ(reversed.shots[1].end_ms, 700);
  EXPECT_EQ(reversed.shots[2].start_ms, 700);
  const auto shown = editor::shown_parts(Edit().retime("reverse").document(), "a", 0, 300);
  ASSERT_EQ(shown.size(), 1U);
  EXPECT_EQ(shown[0].start_ms, 700);
  EXPECT_EQ(shown[0].end_ms, 1000);

  // A ramp and the clip after it aren't one, so its cut word counts.
  Edit two(json::array({source_clip("c1", 0, 0, 700), source_clip("c2", 700, 700, 2000)}));
  EXPECT_TRUE(editor::find_issues(two.document(), indexes, two.context().assets).empty());
  two.ramp({{0, 100}, {700, 200}});
  const auto issues = editor::find_issues(two.document(), indexes, two.context().assets);
  ASSERT_EQ(issues.size(), 1U);
  EXPECT_EQ(issues[0].item_id, "c2");
}

TEST(Retime, TellsTheAgent) {
  const auto time = [](const Clip& clip) {
    return to_json(rfl::Generic(*editor::properties_view(clip, std::nullopt))).at("time");
  };
  const auto speed = [](Ms at, int percent) {
    return json{{"at_ms", at}, {"speed_percent", percent}};
  };
  EXPECT_EQ(time(Edit().retime("reverse").clip()),
            (json{{"kind", "reversed"}, {"speeds", json::array({speed(0, -100)})}}));
  EXPECT_EQ(
      time(Edit().freeze(400, 500).clip()),
      (json{{"kind", "custom"}, {"speeds", {speed(0, 100), speed(400, 0), speed(900, 100)}}}));
  // The ramp has 16 lines, and the mean of all is 200.
  const json ramp = time(Edit().ramp({{0, 100}, {1000, 300}}).clip());
  EXPECT_EQ(ramp.at("kind"), "ramp");
  EXPECT_EQ(ramp.at("speeds").size(), 10U);
  const json loops = time(Edit().retime("loop", {{"times", 12}}).clip());
  EXPECT_EQ(loops.at("speeds").size(), 10U);
  EXPECT_EQ(loops.at("more"), 2);
  EXPECT_NE(editor::format_track(Edit().retime("reverse").document().tracks.front())
                .find("a@0s reversed]"),
            std::string::npos);
}

TEST(Retime, DragsOnlyMakeItShorter) {
  Edit edit;
  edit.ramp({{0, 100}, {1000, 300}});
  const auto trimmed = [&](editor::DragKind edge, Ms to) {
    Edit copy = edit;
    for (const auto& request :
         editor::trim_to(edit.document(), edit.context(), edit.clip(), edge, to, false)) {
      copy.run(request.op, to_json(request.params));
    }
    return std::pair(copy.clip().timeline_start_ms, editor::end_ms(copy.clip()));
  };
  using Range = std::pair<Ms, Ms>;
  EXPECT_EQ(trimmed(editor::DragKind::trim_end, 900), Range(0, 500));
  EXPECT_EQ(trimmed(editor::DragKind::trim_end, 300), Range(0, 300));
  EXPECT_EQ(trimmed(editor::DragKind::trim_start, 200), Range(200, 500));
  for (Ms to = -50; to < 500; ++to) {
    EXPECT_LE(trimmed(editor::DragKind::trim_end, to).second, 500) << to;
    EXPECT_EQ(trimmed(editor::DragKind::trim_start, to).second, 500) << to;
  }
}

}  // namespace
