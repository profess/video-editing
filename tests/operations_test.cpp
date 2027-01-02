// What the shared case format can't express: params checking, tool schemas, read tools, and
// details of single operations.
#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <map>
#include <nlohmann/json.hpp>
#include <optional>
#include <set>
#include <string>

#include "document/effects.hpp"
#include "document/generic.hpp"
#include "document/invariants.hpp"
#include "document/shapes.hpp"
#include "document/sound_effects.hpp"
#include "document/timeline.hpp"
#include "operations/compare.hpp"
#include "support.hpp"

namespace {

using editor::apply_operation;
using nlohmann::json;
namespace fs = std::filesystem;

const fs::path kFixtures = FIXTURES_DIR;

json asset(int duration_ms, bool has_audio = true, bool has_video = true) {
  return {{"duration_ms", duration_ms},
          {"width", 1920},
          {"height", 1080},
          {"fps_num", 30},
          {"fps_den", 1},
          {"has_audio", has_audio},
          {"has_video", has_video}};
}

json clip(const std::string& id, const std::string& asset_id, int start, int in, int out) {
  return {{"id", id},
          {"asset_id", asset_id},
          {"timeline_start_ms", start},
          {"source_in_ms", in},
          {"source_out_ms", out}};
}

/// Main track [c1 0-10 s] [c2 10-20 s], an empty upper track `v2`, and text t1.
json two_clips() {
  return json::parse(R"({
    "settings": {},
    "tracks": [
      {"kind": "video", "id": "video", "name": "Main", "clips": [
        {"id": "c1", "asset_id": "a", "timeline_start_ms": 0,
         "source_in_ms": 0, "source_out_ms": 10000},
        {"id": "c2", "asset_id": "a", "timeline_start_ms": 10000,
         "source_in_ms": 0, "source_out_ms": 10000}]},
      {"kind": "video", "id": "v2", "name": "Upper"},
      {"kind": "overlay", "id": "text", "name": "Text", "items": [
        {"id": "t1", "text": "x", "timeline_start_ms": 0, "duration_ms": 1000,
         "style": {"color": "#FF0000", "font_size": 90}}]}
    ]})");
}

const json kAssets = {{"a", asset(20000)}};

editor::OperationResult apply(const json& document, const std::string& op, const json& params) {
  return apply_operation(parse(document), op, generic(params), make_context(kAssets));
}

std::optional<editor::OperationError> rejection(const std::string& op, const json& params) {
  try {
    apply(two_clips(), op, params);
  } catch (const editor::OperationError& error) {
    return error;
  }
  return std::nullopt;
}

// --- params ---

struct BadParams {
  std::string name;
  std::string op;
  json params;
  std::optional<std::string> field;
};

void PrintTo(const BadParams& c, std::ostream* out) { *out << c.name; }

class InvalidParams : public testing::TestWithParam<BadParams> {};

TEST_P(InvalidParams, NameTheFieldAtFault) {
  const auto error = rejection(GetParam().op, GetParam().params);
  ASSERT_TRUE(error) << "accepted";
  EXPECT_EQ(error->rule, "params_invalid") << error->what();
  EXPECT_EQ(error->field, GetParam().field) << error->what();
}

const json kRange = {{"start_ms", 0}, {"end_ms", 1000}};

INSTANTIATE_TEST_SUITE_P(
    Operations, InvalidParams,
    testing::Values(
        BadParams{"not an object", "split_clip", json::array(), std::nullopt},
        BadParams{"null for a required field",
                  "split_clip",
                  {{"clip_id", "c1"}, {"at_ms", nullptr}},
                  "at_ms"},
        BadParams{"first of several", "split_clip", json::object(), "clip_id"},
        BadParams{"fraction", "split_clip", {{"clip_id", "c1"}, {"at_ms", 1.5}}, "at_ms"},
        BadParams{
            "word for a number", "split_clip", {{"clip_id", "c1"}, {"at_ms", "soon"}}, "at_ms"},
        BadParams{"number for a string", "split_clip", {{"clip_id", 1}, {"at_ms", 5}}, "clip_id"},
        BadParams{"huge time",
                  "move_clip",
                  {{"clip_id", "c1"}, {"timeline_start_ms", 9223372036854775807}},
                  "timeline_start_ms"},
        BadParams{"inside a list",
                  "remove_ranges",
                  {{"ranges", {kRange, {{"start_ms", 0}}}}},
                  "ranges.1.end_ms"},
        BadParams{"nested",
                  "add_text",
                  {{"text", "x"},
                   {"timeline_start_ms", 0},
                   {"duration_ms", 1000},
                   {"style", {{"position", "left"}}}},
                  "style.position"},
        BadParams{"over a limit",
                  "update_text",
                  {{"text_id", "t1"}, {"style", {{"font_size", 401}}}},
                  "style.font_size"},
        BadParams{"name too long",
                  "update_track",
                  {{"track_id", "v2"}, {"name", std::string(65, 'x')}},
                  "name"},
        BadParams{"too many ranges", "remove_ranges", {{"ranges", json(501, kRange)}}, "ranges"},
        BadParams{"two destinations",
                  "add_clip",
                  {{"asset_id", "a"}, {"track_id", "v2"}, {"new_track", {{"kind", "video"}}}},
                  std::nullopt}),
    test_name<BadParams>);

TEST(Params, LenientValuesAreConvertedLikeTheWebApp) {
  for (const json& at : {json(5000), json(5000.0), json("5000"), json(" 5000.0 ")}) {
    const auto result = apply(two_clips(), "split_clip", {{"clip_id", "c1"}, {"at_ms", at}});
    EXPECT_EQ(result.created_ids.size(), 1u) << at;
  }
  const auto result =
      apply(two_clips(), "delete_clip", {{"clip_id", "c1"}, {"ripple", "true"}, {"unknown", 1}});
  EXPECT_EQ(editor::duration_ms(result.document), 10000);
}

TEST(Params, TakeDecimalsWhereTheyAreAllowed) {
  const auto stored = [](const json& width) -> json {
    try {
      const auto result = apply(two_clips(), "add_shape",
                                {{"shape", "star"},
                                 {"timeline_start_ms", 0},
                                 {"duration_ms", 1000},
                                 {"style", {{"width_percent", width}}}});
      for (const editor::Track& track : result.document.tracks) {
        for (const editor::ShapeItem& shape : editor::shapes_of(track)) {
          return editor::width_percent(shape.style);
        }
      }
      return "no shape";
    } catch (const editor::OperationError& error) {
      return error.what();
    }
  };
  EXPECT_EQ(stored(1.25), 1.25);
  EXPECT_EQ(stored(2), 2.0);
  EXPECT_EQ(stored(" 1.5 "), 1.5);
  EXPECT_EQ(stored("2"), 2.0);
  EXPECT_EQ(stored(0.1), 0.1);
  EXPECT_EQ(stored(0.09), "Input should be greater than or equal to 0.1");
  EXPECT_EQ(stored(300.5), "Input should be less than or equal to 300");
  for (const char* text : {"", "1.5x", "nan", "inf", "1,5", "0x10"}) {
    EXPECT_EQ(stored(text), "Input should be a valid number") << text;
  }
}

TEST(Params, NullMeansOmittedForOptionalFields) {
  const auto result = apply(two_clips(), "add_clip", {{"asset_id", "a"}, {"track_id", nullptr}});
  EXPECT_EQ(editor::duration_ms(result.document), 40000);
}

// --- what the agent sees ---

TEST(ToolSchemas, AreExactlyTheWebApps) {
  const json expected = read_json(kFixtures / "tools.json");
  json actual = json::object();
  for (const auto& spec : editor::operations()) {
    actual[spec.name] = {{"description", spec.description},
                         {"mutates", static_cast<bool>(spec.edit)},
                         {"agent", true},
                         {"parameters", to_json(spec.params_schema)}};
  }
  for (const auto& [name, tool] : expected.items()) {
    ASSERT_TRUE(actual.contains(name)) << name;
    EXPECT_EQ(actual[name], tool) << name << " differs: " << json::diff(tool, actual[name]);
  }
  EXPECT_EQ(
      actual.size(),
      expected.size() + 26);  // plan 10: 4, plan 21: set_effects, plans 22 and 23: 6 each,
                              // plan 24: 3, plan 25: 2, plan 26: 1, plans 27, 28 and 29: 1 each
}

TEST(ReadTools, ReturnWhatTheWebAppReturns) {
  const auto fixture = read_ordered_json(kFixtures / "read_tools.json");
  const auto document = parse(json::parse(fixture.at("document").dump()));
  const auto context = make_context(fixture.at("assets"));
  for (const auto& [name, expected] : fixture.at("results").items()) {
    const json params = name == "get_media_info" ? json{{"asset_id", "v"}} : json::object();
    const json actual = to_json(editor::run_read_tool(document, name, generic(params), context));
    EXPECT_EQ(actual, json::parse(expected.dump())) << name;
  }
}

TEST(ReadTools, TellOnlyWhatAPictureHas) {
  const auto context = make_context(json{{"logo",
                                          {{"duration_ms", 5000},
                                           {"width", 400},
                                           {"height", 300},
                                           {"fps_num", 1},
                                           {"fps_den", 1},
                                           {"has_audio", false},
                                           {"is_still", true}}}});
  const auto read = [&](const char* tool, const json& params) {
    return to_json(editor::run_read_tool(parse(two_clips()), tool, generic(params), context));
  };
  json expected = {{"asset_id", "logo"},
                   {"filename", context.assets.at(0).original_filename},
                   {"kind", "picture"},
                   {"width", 400},
                   {"height", 300}};
  EXPECT_EQ(read("list_assets", json::object()), json::array({expected}));
  expected["note"] =
      "A picture has no start or end: source times may be below 0 or as large as needed.";
  EXPECT_EQ(read("get_media_info", {{"asset_id", "logo"}}), expected);
}

TEST(ReadTools, RejectEditsAndUnknownAssets) {
  const auto rule = [](const std::string& name, const json& params) {
    try {
      editor::run_read_tool(parse(two_clips()), name, generic(params), make_context(kAssets));
    } catch (const editor::OperationError& error) {
      return error.rule;
    }
    return std::string("accepted");
  };
  EXPECT_EQ(rule("delete_clip", {{"clip_id", "c1"}}), "not_read_only");
  EXPECT_EQ(rule("get_media_info", {{"asset_id", "zzz"}}), "asset_not_found");
}

// --- effects ---

TEST(Effects, HaveASoundTable) {
  std::set<std::string> types;
  std::set<int> codes;
  const auto description =
      std::ranges::find(editor::operations(), "set_effects", &editor::OperationSpec::name)
          ->description;
  // As the struct in document.hpp has them.
  const std::map<std::string, std::pair<int, int>> limits = {{"amount_percent", {-100, 100}},
                                                             {"size_percent", {0, 100}},
                                                             {"angle_degrees", {0, 360}},
                                                             {"hue_degrees", {0, 360}}};
  for (const editor::EffectKind& kind : editor::effect_kinds()) {
    SCOPED_TRACE(kind.type);
    EXPECT_TRUE(editor::EffectType::from_string(kind.type));
    EXPECT_TRUE(types.insert(kind.type).second);
    EXPECT_TRUE(codes.insert(kind.code).second);
    EXPECT_NE(description.find("\n" + kind.type + ": "), std::string::npos);
    for (const editor::EffectSetting& setting : editor::effect_settings()) {
      const auto& range = kind.*setting.range;
      if (!range) continue;
      EXPECT_LE(range->least, range->preset) << setting.name;
      EXPECT_LE(range->preset, range->most) << setting.name;
      EXPECT_GE(range->least, limits.at(setting.name).first);
      EXPECT_LE(range->most, limits.at(setting.name).second);
    }
  }
  EXPECT_EQ(types.size(), editor::EffectType::size());
  EXPECT_LT(description.size(), 900 * 4U);
}

json effects_of_first(const editor::ProjectDocument& document) {
  return json::parse(editor::write_document(document))
      .at("tracks")[0]
      .at("clips")[0]
      .value("effects", json());
}

TEST(Effects, AreStoredWithoutUsualValues) {
  const auto result =
      apply(two_clips(), "set_effects",
            {{"clip_ids", {"c1"}},
             {"effects",
              {{{"type", "blur"}, {"amount_percent", 30}, {"enabled", true}},
               {{"type", "glow"}, {"amount_percent", 41}, {"size_percent", nullptr}},
               {{"type", "mirror"}, {"angle_degrees", 0}, {"enabled", false}}}}});
  EXPECT_EQ(effects_of_first(result.document),
            json::parse(R"([{"type": "blur"}, {"type": "glow", "amount_percent": 41},
                            {"type": "mirror", "enabled": false}])"));
  // Removing the last one leaves no empty list behind.
  const auto none = apply_operation(
      result.document, "set_effects",
      generic(json{{"clip_ids", {"c1"}}, {"effects", json::array()}, {"mode", "replace"}}),
      make_context(kAssets));
  EXPECT_TRUE(effects_of_first(none.document).is_null());
}

TEST(Effects, ThatAreRefusedChangeNothing) {
  json start = two_clips();
  start["tracks"][0]["clips"][1]["effects"] = json(8, {{"type", "blur"}});
  const auto document = parse(start);
  const std::string before = editor::write_document(document);
  // The first clip has room for it, the second hasn't.
  EXPECT_THROW(
      apply_operation(document, "set_effects",
                      generic(json{{"clip_ids", {"c1", "c2"}}, {"effects", {{{"type", "glow"}}}}}),
                      make_context(kAssets)),
      editor::OperationError);
  EXPECT_EQ(editor::write_document(document), before);
}

TEST(Effects, MustBeValidInADocument) {
  const std::vector<json> wrong = {
      json::array(),
      json(9, {{"type", "blur"}}),
      {{{"type", "blur"}, {"size_percent", 5}}},
      {{{"type", "blur"}, {"amount_percent", -5}}},
      {{{"type", "blur"}, {"amount_percent", 30}}},
      {{{"type", "blur"}, {"enabled", true}}},
      {{{"type", "blur"}, {"amount_keyframes", json::array()}}},
      {{{"type", "blur"}, {"amount_keyframes", {{{"at_ms", 0}, {"value", 101}}}}}},
      {{{"type", "blur"},
        {"amount_keyframes", {{{"at_ms", 5}, {"value", 1}}, {{"at_ms", 5}, {"value", 2}}}}}},
      {{{"type", "blur"},
        {"amount_percent", 5},
        {"amount_keyframes", {{{"at_ms", 5}, {"value", 1}}, {{"at_ms", 6}, {"value", 2}}}}}},
      {{{"type", "mirror"},
        {"amount_keyframes", {{{"at_ms", 5}, {"value", 1}}, {{"at_ms", 6}, {"value", 2}}}}}},
  };
  const auto context = make_context(kAssets);
  for (const json& effects : wrong) {
    json document = two_clips();
    document["tracks"][0]["clips"][0]["effects"] = effects;
    EXPECT_THROW(editor::validate_document(parse(document), context.assets),
                 editor::InvariantViolation)
        << effects;
  }
}

TEST(Masks, MustBeValidInADocument) {
  const json place = {{"at_ms", 0}, {"x", 500}, {"y", 500}, {"width", 500}, {"height", 500}};
  const auto with = [&](const json& changes) {
    json changed = place;
    changed.update(changes);
    return changed;
  };
  const auto mask = [](const json& places, const json& more = json::object(),
                       const char* shape = "rectangle") {
    json area = {{"shape", shape}, {"places", places}};
    area.update(more);
    return json{{"areas", json::array({area})}};
  };
  const auto also = [](json mask, const char* field, const json& value) {
    mask[field] = value;
    return mask;
  };
  const json good = mask(json::array({place}));
  const json range = {{"start_ms", 0}, {"end_ms", 5}};
  const auto is_valid = [](const json& mask, bool of_effect) {
    json document = two_clips();
    json& clip = document["tracks"][0]["clips"][0];
    if (of_effect) {
      clip["effects"] = {{{"type", "blur"}, {"mask", mask}}};
    } else {
      clip["mask"] = mask;
    }
    try {
      editor::validate_document(parse(document), make_context(kAssets).assets);
    } catch (const editor::InvariantViolation&) {
      return false;
    }
    return true;
  };
  EXPECT_TRUE(is_valid(good, false));
  EXPECT_TRUE(is_valid(good, true));
  EXPECT_TRUE(is_valid(also(good, "searched", range), true));
  EXPECT_FALSE(is_valid(also(good, "searched", range), false));
  const std::vector<json> wrong = {
      {{"areas", json::array()}},
      {{"areas", json(9, good["areas"][0])}},
      mask(json::array()),
      mask(json::array({with({{"at_ms", 5}})})),
      mask(json::array({place, place})),
      mask(json::array({with({{"at_ms", 5}}), place})),
      mask(json::array({with({{"x", -1001}})})),
      mask(json::array({with({{"y", 2001}})})),
      mask(json::array({with({{"width", -1}})})),
      mask(json::array({with({{"height", 3001}})})),
      mask(json::array({place}), {{"corner_percent", 0}}),
      mask(json::array({place}), {{"rotation_degrees", 0}}),
      mask(json::array({place}), {{"corner_percent", 5}}, "ellipse"),
      also(good, "feather_percent", 0),
      also(good, "inverted", false),
      also(good, "searched", {{"start_ms", 6}, {"end_ms", 5}}),
  };
  for (const json& one : wrong) EXPECT_FALSE(is_valid(one, true)) << one;
}

/// The outline of a person comes with the picture, so its area says nothing about a place.
TEST(Masks, OfAPersonHaveNoPlaces) {
  const auto is_valid = [](const json& mask, bool of_effect) {
    json document = two_clips();
    json& clip = document["tracks"][0]["clips"][0];
    if (of_effect) {
      clip["effects"] = {{{"type", "blur"}, {"mask", mask}}};
    } else {
      clip["mask"] = mask;
    }
    try {
      editor::validate_document(parse(document), make_context(kAssets).assets);
    } catch (const editor::InvariantViolation&) {
      return false;
    }
    return true;
  };
  const json person = {{"shape", "person"}, {"places", json::array()}};
  const json place = {{"at_ms", 0}, {"x", 500}, {"y", 500}, {"width", 500}, {"height", 500}};
  const json rectangle = {{"shape", "rectangle"}, {"places", {place}}};
  for (const bool of_effect : {false, true}) {
    EXPECT_TRUE(is_valid({{"areas", {person}}}, of_effect));
    EXPECT_TRUE(is_valid({{"areas", {person}}, {"inverted", true}}, of_effect));
    for (const json& wrong : std::vector<json>{
             {{"areas", {{{"shape", "person"}, {"places", {place}}}}}},
             {{"areas", {{{"shape", "rectangle"}, {"places", json::array()}}}}},
             {{"areas", {person, rectangle}}},
             {{"areas", {person, person}}},
             {{"areas",
               {{{"shape", "person"}, {"places", json::array()}, {"rotation_degrees", 5}}}}},
             {{"areas", {person}}, {"feather_percent", 5}},
             {{"areas", {person}}, {"searched", {{"start_ms", 0}, {"end_ms", 5}}}},
         }) {
      EXPECT_FALSE(is_valid(wrong, of_effect)) << wrong;
    }
  }
}

/// Times of another file mean nothing: then the whole picture is blurred until somebody looks.
TEST(Masks, OfFacesAreUnknownInAnotherFile) {
  json start = two_clips();
  start["tracks"][0]["clips"][0]["effects"] = json::parse(R"([{"type": "blur", "mask": {
      "areas": [{"shape": "ellipse", "places": [
        {"at_ms": 0, "x": 200, "y": 500, "width": 100, "height": 100},
        {"at_ms": 2000, "x": 400, "y": 500, "width": 100, "height": 100}]}],
      "searched": {"start_ms": 0, "end_ms": 20000}}}])");
  const auto context = make_context(json{{"a", asset(20000)}, {"b", asset(20000)}});
  const auto mask = [&](const json& params) {
    const auto result = apply_operation(parse(start), "replace_clip", generic(params), context);
    return effects_of_first(result.document)[0]["mask"];
  };
  const json other = mask({{"clip_id", "c1"}, {"asset_id", "b"}, {"source_in_ms", 3000}});
  EXPECT_EQ(other["searched"], json::parse(R"({"start_ms": 0, "end_ms": 0})"));
  EXPECT_EQ(other["areas"][0]["places"].size(), 1U);
  const json same = mask({{"clip_id", "c1"}, {"asset_id", "a"}, {"source_in_ms", 3000}});
  EXPECT_EQ(same, start["tracks"][0]["clips"][0]["effects"][0]["mask"]);
}

// --- single operations ---

TEST(Operations, UpdateTextKeepsUnchangedStyleFields) {
  const auto result =
      apply(two_clips(), "update_text", {{"text_id", "t1"}, {"style", {{"background", true}}}});
  const json style = json::parse(editor::write_document(result.document))
                         .at("tracks")[2]
                         .at("items")[0]
                         .at("style");
  EXPECT_EQ(
      style,
      (json{
          {"color", "#FF0000"}, {"font_size", 90}, {"background", true}, {"position", "bottom"}}));
}

TEST(Operations, BlockedRippleNamesTheTrackAndClip) {
  json document = two_clips();
  document["tracks"][1]["clips"] = {clip("b1", "a", 5000, 0, 3000)};
  try {
    apply(document, "delete_clip", {{"clip_id", "c1"}, {"ripple", true}});
    FAIL() << "accepted";
  } catch (const editor::OperationError& error) {
    const std::string message = error.what();
    EXPECT_EQ(error.rule, "ripple_blocked");
    EXPECT_NE(message.find("'Upper'"), std::string::npos) << message;
    EXPECT_NE(message.find("b1"), std::string::npos) << message;
    EXPECT_NE(message.find("remove_ranges"), std::string::npos) << message;
  }
}

TEST(Operations, MasksThatMoveAndStabilisingNameEveryClip) {
  const json place = {{"y_percent", 50}, {"width_percent", 20}, {"height_percent", 20}};
  json first = place;
  first.update({{"at_ms", 0}, {"x_percent", 20}});
  json second = place;
  second.update({{"at_ms", 1000}, {"x_percent", 80}});
  const auto mask = [&](const char* id, int from) {
    json areas = {{{"shape", "ellipse"}, {"places", {first, second}}}};
    for (json& at : areas[0]["places"]) at["at_ms"] = at["at_ms"].get<int>() + from;
    return json{{"clip_ids", {id}}, {"mask", {{"areas", areas}}}};
  };
  const auto refused = [](const json& document, const char* op, const json& params) {
    try {
      apply(document, op, params);
    } catch (const editor::OperationError& error) {
      EXPECT_EQ(error.rule, "mask_moves_when_stabilised");
      return std::string(error.what());
    }
    return std::string("accepted");
  };
  const auto after = [](const json& document, const char* op, const json& params) {
    return json::parse(editor::write_document(apply(document, op, params).document));
  };
  const json start = two_clips();
  const json& clips = start["tracks"][0]["clips"];
  const auto start_of = [&](std::size_t i) { return clips[i]["timeline_start_ms"].get<int>(); };
  json moving = after(start, "set_mask", mask("c1", start_of(0)));
  moving = after(moving, "set_mask", mask("c2", start_of(1)));
  EXPECT_EQ(
      refused(moving, "set_processing", {{"clip_ids", {"c1", "c2"}}, {"stabilise_percent", 50}}),
      "c1, c2 have masks that move; remove them first (blurred faces: blur_faces with remove), or "
      "leave these clips out");
  const json calm =
      after(start, "set_processing", {{"clip_ids", {"c1"}}, {"stabilise_percent", 50}});
  EXPECT_EQ(refused(calm, "set_mask", mask("c1", start_of(0))),
            "c1 is stabilised; set stabilise_percent to 0 first");
}

TEST(Operations, AddTextNeedsAnOverlayTrack) {
  json document = two_clips();
  document["tracks"].erase(2);
  try {
    apply(document, "add_text", {{"text", "Hi"}, {"timeline_start_ms", 0}, {"duration_ms", 1000}});
    FAIL() << "accepted";
  } catch (const editor::OperationError& error) {
    EXPECT_EQ(error.rule, "no_overlay_track");
  }
}

TEST(Operations, NewTrackAndClipShareOneOperation) {
  const auto result =
      apply(two_clips(), "move_clip",
            {{"clip_id", "c2"}, {"timeline_start_ms", 0}, {"new_track", {{"kind", "video"}}}});
  EXPECT_EQ(result.created_ids, editor::CreatedIds{"n1"});
  const auto& added = result.document.tracks.at(2);
  EXPECT_EQ(editor::track_id(added), "n1");
  EXPECT_EQ(editor::track_name(added), "Video 3");
  EXPECT_EQ(editor::clips_of(added)->at(0).id, "c2");
}

TEST(Operations, OutputFlagsCanBeSet) {
  const auto result = apply(two_clips(), "update_track",
                            {{"track_id", "video"}, {"hidden", true}, {"muted", true}});
  const json track = json::parse(editor::write_document(result.document)).at("tracks")[0];
  EXPECT_EQ(track.at("hidden"), true);
  EXPECT_EQ(track.at("muted"), true);
}

TEST(Operations, TracksAndTheWholeVideoHaveASound) {
  const auto written = [](const editor::OperationResult& result) {
    return json::parse(editor::write_document(result.document));
  };
  const auto set = [&](const json& document, json params) {
    params["track_id"] = "video";
    return written(apply(document, "update_track", params));
  };
  const json changed =
      set(two_clips(), {{"volume_percent", 60}, {"pan_percent", -30}, {"duck_percent", 70}});
  EXPECT_EQ(changed.at("tracks")[0].at("volume_percent"), 60);
  EXPECT_EQ(changed.at("tracks")[0].at("pan_percent"), -30);
  EXPECT_EQ(changed.at("tracks")[0].at("duck_percent"), 70);
  const json back =
      set(changed, {{"volume_percent", 100}, {"pan_percent", 0}, {"duck_percent", 0}});
  for (const char* field : {"volume_percent", "pan_percent", "duck_percent"}) {
    EXPECT_FALSE(back.at("tracks")[0].contains(field)) << field;
    try {
      apply(two_clips(), "update_track", {{"track_id", "text"}, {field, 50}});
      ADD_FAILURE() << field;
    } catch (const editor::OperationError& error) {
      EXPECT_EQ(error.rule, "track_kind_mismatch");
      EXPECT_EQ(error.field, field);
    }
  }
  const json loud = written(apply(two_clips(), "set_master_volume", {{"volume_percent", 140}}));
  EXPECT_EQ(loud.at("sound"), json({{"volume_percent", 140}}));
  EXPECT_FALSE(
      written(apply(loud, "set_master_volume", {{"volume_percent", 100}})).contains("sound"));
  EXPECT_THROW(apply(loud, "set_master_volume", {{"volume_percent", 140}}), editor::OperationError);
}

TEST(Operations, TheAgentCannotForceDeleteATrack) {
  auto context = make_context(kAssets);
  context.actor = editor::Actor::agent;
  const auto document = parse(two_clips());
  const json params = {{"track_id", "video"}, {"force", true}};
  try {
    apply_operation(document, "delete_track", generic(params), context);
    FAIL() << "accepted";
  } catch (const editor::OperationError& error) {
    EXPECT_EQ(error.rule, "agent_force_delete_not_allowed");
  }
  context.actor = editor::Actor::user;
  EXPECT_EQ(
      apply_operation(document, "delete_track", generic(params), context).document.tracks.size(),
      2u);
}

// --- invariants ---

// --- quick edits (plan 22) ---

/// A 0-4 s, B 4-9 s from 1 s and C 9-12 s from 2 s of a file of 10 s.
json three_clips() {
  json document = two_clips();
  document["tracks"][0]["clips"] = {clip("A", "ten", 0, 0, 4000),
                                    clip("B", "ten", 4000, 1000, 6000),
                                    clip("C", "ten", 9000, 2000, 5000)};
  return document;
}
const json kTen = {{"ten", asset(10'000)}, {"four", asset(4000)}, {"a", asset(20'000)}};

std::string refusal(const editor::ProjectDocument& document, const std::string& op,
                    const json& params) {
  try {
    apply_operation(document, op, generic(params), make_context(kTen));
  } catch (const editor::OperationError& error) {
    return error.what();
  }
  return "not refused";
}

TEST(QuickEdits, SayHowFarACutCanMove) {
  const auto document = parse(three_clips());
  const auto roll = [&](int by) {
    return refusal(document, "roll_slip_slide",
                   {{"clip_id", "B"}, {"mode", "roll"}, {"by_ms", by}});
  };
  EXPECT_THAT(roll(-1001), testing::HasSubstr("from -1000 to 4983"));
  EXPECT_THAT(roll(4984), testing::HasSubstr("from -1000 to 4983"));
  EXPECT_THAT(
      refusal(document, "roll_slip_slide", {{"clip_id", "C"}, {"mode", "slide"}, {"by_ms", -9001}}),
      testing::HasSubstr("from -4983 to 4000"));
  EXPECT_THAT(refusal(document, "replace_clip", {{"clip_id", "B"}, {"asset_id", "four"}}),
              testing::HasSubstr("4000"));
}

TEST(QuickEdits, KeepAnimationsInPlaceWhenTheSourceMoves) {
  json start = three_clips();
  start["tracks"][0]["clips"][1]["animations"] = json::parse(
      R"([{"property": "scale_percent", "keyframes": [{"at_ms": 2000, "value": 120}]}])");
  const auto document = parse(start);
  const auto keyframe = [&](const std::string& op, const json& params) {
    const auto after = apply_operation(document, op, generic(params), make_context(kTen)).document;
    return json::parse(editor::write_document(
        after))["tracks"][0]["clips"][1]["animations"][0]["keyframes"][0]["at_ms"];
  };
  EXPECT_EQ(keyframe("roll_slip_slide", {{"clip_id", "B"}, {"mode", "slip"}, {"by_ms", 300}}),
            2300);
  EXPECT_EQ(keyframe("replace_clip", {{"clip_id", "B"}, {"asset_id", "a"}, {"source_in_ms", 5000}}),
            6000);
}

TEST(QuickEdits, JoiningUndoesASplitExactly) {
  json start = three_clips();
  start["tracks"][0]["clips"][1].update(json::parse(R"({
    "fade_in_ms": 100, "fade_out_ms": 200, "scale_percent": 120, "effects": [{"type": "glow"}],
    "mask": {"areas": [{"shape": "ellipse", "places": [
      {"at_ms": 0, "x": 500, "y": 500, "width": 300, "height": 300}]}]},
    "transition_in": {"type": "dissolve", "duration_ms": 400}})"));
  const auto document = parse(start);
  const auto context = make_context(kTen);
  const auto split = apply_operation(document, "split_clip",
                                     generic(json{{"clip_id", "B"}, {"at_ms", 6000}}), context);
  const auto joined =
      apply_operation(split.document, "join_clips",
                      generic(json{{"clip_ids", {split.created_ids.front()}}}), context);
  EXPECT_EQ(editor::write_document(joined.document), editor::write_document(document));
}

TEST(QuickEdits, HaveShortDescriptions) {
  const std::set<std::string> names = {"roll_slip_slide", "copy_items", "replace_clip",
                                       "close_gaps",      "join_clips", "copy_properties"};
  std::size_t length = 0;
  for (const auto& spec : editor::operations()) {
    if (names.contains(spec.name)) {
      length += spec.description.size() + rfl::json::write(spec.params_schema).size();
    }
  }
  EXPECT_LT(length, 1200U * 4);
}

TEST(Invariants, CatchDocumentsAnOperationMustNotProduce) {
  const auto violation = [](const json& document, const json& assets) {
    try {
      editor::validate_document(parse(document), make_context(assets).assets);
    } catch (const editor::InvariantViolation& error) {
      return std::string(error.what());
    }
    return std::string("valid");
  };
  EXPECT_EQ(violation(two_clips(), kAssets), "valid");
  EXPECT_EQ(violation(two_clips(), {{"a", asset(20000, true, false)}}),
            "clip c1 on a video track has no video");

  json overlapping = two_clips();
  overlapping["tracks"][0]["clips"][1]["timeline_start_ms"] = 9000;
  EXPECT_EQ(violation(overlapping, kAssets), "clip c2 overlaps the previous clip");

  json silent = two_clips();
  silent["tracks"][0]["kind"] = "audio";
  EXPECT_EQ(violation(silent, {{"a", asset(20000, false)}}),
            "clip c1 on an audio track has no audio");

  // `parse_document` refuses these sizes, so they can only come from an operation.
  const auto size_is_valid = [](int width, int height) {
    editor::ProjectDocument document = parse(two_clips());
    document.settings.width = editor::IntBetween<16, 3840>(width);
    document.settings.height = editor::IntBetween<16, 3840>(height);
    document.settings.fps = editor::IntBetween<24, 240>(120);
    try {
      editor::validate_document(document, make_context(kAssets).assets);
    } catch (const editor::InvariantViolation&) {
      return false;
    }
    return true;
  };
  EXPECT_TRUE(size_is_valid(1080, 1920));
  EXPECT_FALSE(size_is_valid(1081, 1920));
  EXPECT_FALSE(size_is_valid(1080, 1921));
  EXPECT_FALSE(size_is_valid(3840, 2160));  // at 120 fps
}

TEST(Operations, ResizeProjectSaysWhatFits) {
  json document = two_clips();
  EXPECT_EQ(editor::raw(apply(document, "resize_project", {{"width", 1080}, {"height", 1920}})
                            .document.settings.height),
            1920);
  document["settings"] = {{"width", 1920}, {"height", 1080}, {"fps", 120}};
  try {
    apply(document, "resize_project", {{"width", 2160}, {"height", 3840}});
    FAIL();
  } catch (const editor::OperationError& error) {
    EXPECT_EQ(error.rule, "size_too_heavy");
    // Twice as many frames as at 60 fps, where 2160 x 3840 just fits: each side by sqrt(2).
    EXPECT_NE(std::string(error.what()).find("at 120 fps"), std::string::npos) << error.what();
    EXPECT_NE(std::string(error.what()).find("1526 x 2714"), std::string::npos) << error.what();
  }
}

// --- comparing documents, as the web app's diffDocuments does ---

/// "c1 changed moved Main (video)" for each change.
std::vector<std::string> changes(const json& before, const json& after) {
  std::vector<std::string> lines;
  for (const editor::DocumentChange& change :
       editor::compare_documents(parse(before), parse(after))) {
    lines.push_back(change.id + " " + rfl::enum_to_string(change.kind) + " " +
                    (change.also_moved ? "moved " : "") + change.track);
  }
  return lines;
}

TEST(Compare, NamesWhatDiffers) {
  using Lines = std::vector<std::string>;
  const json before = two_clips();
  EXPECT_EQ(changes(before, before), Lines{});

  json split = before;
  json& clips = split["tracks"][0]["clips"];
  clips[0]["source_out_ms"] = 4000;
  clips.insert(clips.begin() + 1, clip("n1", "a", 4000, 4000, 10000));
  EXPECT_EQ(changes(before, split), (Lines{"c1 changed Main (video)", "n1 created Main (video)"}));

  json ripple = before;
  ripple["tracks"][0]["clips"] = {clip("c2", "a", 0, 0, 10000)};
  EXPECT_EQ(changes(before, ripple), (Lines{"c2 moved Main (video)", "c1 removed Main (video)"}));

  json trimmed = before;
  trimmed["tracks"][0]["clips"] = {clip("c2", "a", 0, 1000, 10000)};
  EXPECT_EQ(changes(before, trimmed),
            (Lines{"c2 changed moved Main (video)", "c1 removed Main (video)"}));

  json other_track = before;
  other_track["tracks"][0]["clips"].erase(1);
  other_track["tracks"][1]["clips"] = {clip("c2", "a", 10000, 0, 10000)};
  EXPECT_EQ(changes(before, other_track), Lines{"c2 moved Upper (video)"});

  json retitled = before;
  retitled["tracks"][2]["items"][0]["text"] = "y";
  EXPECT_EQ(changes(before, retitled), Lines{"t1 changed Text (overlay)"});
}

TEST(Compare, ListsTracksLast) {
  using Lines = std::vector<std::string>;
  const json before = two_clips();
  json after = before;
  std::swap(after["tracks"][0], after["tracks"][1]);
  after["tracks"][0]["muted"] = true;
  after["tracks"][2]["items"] = json::array();
  after["tracks"].push_back({{"kind", "audio"}, {"id", "a1"}, {"name", "Music"}});
  EXPECT_EQ(changes(before, after),
            (Lines{"t1 removed Text (overlay)", "v2 changed moved Upper (video)",
                   "video moved Main (video)", "a1 created Music (audio)"}));
  json fewer = before;
  fewer["tracks"].erase(1);
  EXPECT_EQ(changes(before, fewer), Lines{"v2 removed Upper (video)"});
  for (const char* field : {"volume_percent", "pan_percent", "duck_percent"}) {
    json louder = before;
    louder["tracks"][0][field] = 50;
    EXPECT_EQ(changes(before, louder), Lines{"video changed Main (video)"}) << field;
    louder["sound"] = {{"volume_percent", 50}};
    EXPECT_EQ(changes(before, louder), (Lines{"video changed Main (video)", "project changed "}));
  }
}

TEST(Compare, CountsCaptions) {
  const auto captions = [](int count, const char* text) {
    json items = json::array();
    for (int i = 0; i < count; ++i) {
      items.push_back({{"kind", "text"},
                       {"id", "x" + std::to_string(i)},
                       {"text", text},
                       {"timeline_start_ms", i * 100},
                       {"duration_ms", 100}});
    }
    json document = two_clips();
    document["tracks"].push_back(
        {{"kind", "overlay"}, {"id", "cap"}, {"name", "C"}, {"captions", true}, {"items", items}});
    return parse(document);
  };
  const auto lines = [](const auto& before, const auto& after) {
    std::vector<std::string> result;
    for (const auto& change : editor::compare_documents(before, after)) {
      if (change.item != editor::DocumentChange::Item::captions) continue;
      result.push_back(std::to_string(change.count) + " " + rfl::enum_to_string(change.kind));
    }
    return result;
  };
  using Lines = std::vector<std::string>;
  EXPECT_EQ(lines(parse(two_clips()), captions(1000, "a")), Lines{"1000 created"});
  EXPECT_EQ(editor::compare_documents(captions(0, "a"), captions(1000, "a")).size(), 1U);
  EXPECT_EQ(lines(captions(5, "a"), captions(3, "b")), (Lines{"2 removed", "3 changed"}));
  EXPECT_EQ(lines(captions(5, "a"), captions(5, "a")), Lines{});
}

// --- sound effects (plan 25) ---

TEST(SoundEffects, HaveASoundTable) {
  std::set<std::string> types;
  const auto description =
      std::ranges::find(editor::operations(), "set_sound_effects", &editor::OperationSpec::name)
          ->description;
  // As the struct in document.hpp has them.
  const std::map<std::string, std::pair<int, int>> limits = {{"amount_percent", {-100, 100}},
                                                             {"frequency_hz", {20, 20000}},
                                                             {"time_ms", {50, 1000}},
                                                             {"semitones", {-12, 12}}};
  for (const editor::SoundEffectKind& kind : editor::sound_effect_kinds()) {
    SCOPED_TRACE(kind.type);
    EXPECT_TRUE(editor::SoundEffectType::from_string(kind.type));
    EXPECT_TRUE(types.insert(kind.type).second);
    EXPECT_NE(description.find("\n" + kind.type + ": "), std::string::npos);
    for (const editor::SoundEffectSetting& setting : editor::sound_effect_settings()) {
      const auto& range = kind.*setting.range;
      if (!range) continue;
      EXPECT_GE(range->least, limits.at(setting.name).first);
      EXPECT_LE(range->most, limits.at(setting.name).second);
    }
  }
  EXPECT_EQ(types.size(), editor::SoundEffectType::size());
}

TEST(SoundEffects, MustBeValidInADocument) {
  for (const json& effects : {json::array(), json(9, {{"type", "bass"}}),
                              json::array({{{"type", "bass"}, {"time_ms", 90}}}),
                              json::array({{{"type", "bass"}, {"amount_percent", 30}}}),
                              json::array({{{"type", "high_pass"}, {"frequency_hz", 3000}}})}) {
    json document = two_clips();
    document["tracks"][0]["clips"][0]["sound_effects"] = effects;
    EXPECT_THROW(editor::validate_document(parse(document), make_context(kAssets).assets),
                 editor::InvariantViolation)
        << effects;
  }
}

// --- texts (plan 23) ---

TEST(FindTexts, ListsPagesInOrderOfTime) {
  const auto text = [](const char* id, const char* words, int start) {
    return json{{"kind", "text"},
                {"id", id},
                {"text", words},
                {"timeline_start_ms", start},
                {"duration_ms", 1000}};
  };
  const auto document = parse(
      {{"settings", json::object()},
       {"tracks",
        {{{"kind", "video"}, {"id", "main"}, {"name", "Main"}},
         {{"kind", "overlay"},
          {"id", "a"},
          {"name", "A"},
          {"items", {text("1", "Über Anna", 0), text("3", "annas", 2000)}}},
         {{"kind", "overlay"}, {"id", "b"}, {"name", "B"}, {"items", {text("2", "no", 1000)}}}}}});
  const auto find = [&](const json& params) {
    const json got = to_json(editor::run_read_tool(document, "find_texts", generic(params),
                                                   make_context(json::object())));
    std::string ids;
    for (const json& found : got.at("texts")) ids += found.at("text_id").get<std::string>();
    return ids + "/" + std::to_string(got.at("total").get<int>());
  };
  EXPECT_EQ(find(json::object()), "123/3");
  EXPECT_EQ(find({{"limit", 2}}), "12/3");
  EXPECT_EQ(find({{"find", "ANNA"}}), "13/2");
  EXPECT_EQ(find({{"find", "über"}}), "1/1");
  EXPECT_EQ(find({{"track_id", "b"}}), "2/1");
  EXPECT_EQ(find({{"start_ms", 1000}, {"end_ms", 2000}}), "2/1");  // only touching the others
  EXPECT_THROW(find({{"track_id", "main"}}), editor::OperationError);
  EXPECT_THROW(find({{"track_id", "gone"}}), editor::OperationError);
}

}  // namespace
