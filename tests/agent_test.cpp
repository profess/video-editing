// The agent against the web app's: its tools, the footage it is shown, what its perception tools
// return, and whole runs with a scripted model. Fixtures: AGENTS.md.
#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <deque>
#include <functional>
#include <nlohmann/json.hpp>
#include <set>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "agent/agent_loop.hpp"
#include "agent/json_text.hpp"
#include "agent/progress.hpp"
#include "agent/prompts/footage_log.hpp"
#include "agent/prompts/library_summary.hpp"
#include "agent/prompts/outline.hpp"
#include "agent/prompts/revise_prompt.hpp"
#include "agent/prompts/system_prompt.hpp"
#include "agent/tools/caption_tools.hpp"
#include "agent/tools/tools.hpp"
#include "document/generic.hpp"
#include "document/properties.hpp"
#include "document/text.hpp"
#include "document/text_style.hpp"
#include "document/timeline.hpp"
#include "support.hpp"

namespace {

using nlohmann::json;
using nlohmann::ordered_json;

struct AgentCase {
  std::string name;
  ordered_json data;
};

void PrintTo(const AgentCase& c, std::ostream* out) { *out << c.name; }

std::vector<AgentCase> cases(const ordered_json& list) {
  std::vector<AgentCase> all;
  for (const auto& data : list) all.push_back({data.at("name"), data});
  return all;
}

editor::FootageIndexes read_footage(const ordered_json& footage) {
  editor::FootageIndexes indexes;
  for (const auto& [id, index] : footage.items()) {
    indexes[id] = {index.at("filename"),
                   rfl::json::read<editor::FootageLayers>(index.at("layers").dump()).value()};
  }
  return indexes;
}

editor::ProjectDocument read_document(const ordered_json& data) {
  return editor::parse_document(data.at("document").dump()).value();
}

/// Answers "<asset>@<ms>" as the JPEG.
struct FakeFrames : editor::FrameSource {
  std::set<std::pair<std::string, editor::Ms>> unavailable;

  std::string frame(const std::string& asset_id, editor::Ms source_ms) override {
    if (unavailable.contains({asset_id, source_ms})) throw editor::FrameUnavailable("no frame");
    return asset_id + "@" + std::to_string(source_ms);
  }
};

/// Plays back replies and records what it was sent.
struct FakeLlm : editor::LlmClient {
  std::deque<std::function<editor::LlmResponse()>> script;
  std::vector<std::vector<editor::Message>> requests;
  std::size_t tool_count = 0;
  /// Reports each answer before it gives it.
  bool reports = false;

  editor::LlmResponse complete(const std::vector<editor::Message>& messages,
                               const std::vector<rfl::Generic>& tools, editor::Deadline,
                               const editor::OnWriting& on_writing) override {
    requests.push_back(messages);
    tool_count = tools.size();
    if (script.empty()) throw editor::LlmError("the script is over");
    const auto step = script.front();
    script.pop_front();
    editor::LlmResponse response = step();
    if (reports) on_writing({.so_far = response, .bytes = 450});
    return response;
  }
};

editor::LlmResponse call(const std::string& tool, const std::string& arguments) {
  return {std::nullopt, {{"x", tool, arguments}}};
}

// --- the timeline's footage and the perception tools ---

class AgentView : public testing::TestWithParam<AgentCase> {};

/// The web app's answer as the desktop gives it: lists of silences and fillers are shorter and
/// always have a total (plan 15 §4.7).
std::string desktop_answer(const std::string& tool, const std::string& web_answer) {
  const char* list = tool == "get_silences" ? "silences" : "fillers";
  if (tool != "get_silences" && tool != "find_fillers") return web_answer;
  const auto web = ordered_json::parse(web_answer);
  const std::size_t more = web.contains("truncated_at_ms") ? 1 : 0;  // in the only such fixture
  const std::size_t total = web.value("total", web.at(list).size() + more);
  ordered_json answer;
  answer[list] = ordered_json::array();
  for (std::size_t i = 0; i < std::min<std::size_t>(total, 100); ++i) {
    answer[list].push_back(web.at(list).at(i));
  }
  answer["total"] = total;
  if (total > 100) {
    if (tool == "get_silences") answer["truncated_at_ms"] = web.at(list).at(100).at("start_ms");
    answer["note"] = std::string("use cut_") + list + " to cut them all";
  }
  for (const auto& [key, value] : web.items()) {
    if (key != list && key != "total" && key != "truncated_at_ms") answer[key] = value;
  }
  return answer.dump();
}

TEST_P(AgentView, MatchesTheWebApp) {
  const ordered_json& data = GetParam().data;
  const auto document = read_document(data);
  FakeFrames frames;
  for (const auto& at : data.at("unavailable")) frames.unavailable.emplace(at.at(0), at.at(1));
  editor::PerceptionContext context{
      read_footage(data.at("footage")), &frames, data.at("calls_left"), {}};

  const auto footage = editor::map_to_timeline(editor::main_track(document), context.footage);
  EXPECT_EQ(editor::format_footage_log(footage, data.at("budget")),
            data.at("log").get<std::string>());

  const auto& tools = editor::perception_tools();
  const auto tool =
      std::ranges::find(tools, data.at("tool").get<std::string>(), &editor::PerceptionTool::name);
  ASSERT_NE(tool, tools.end());
  try {
    const auto seen = tool->run(document, generic(data.at("arguments")), context);
    ASSERT_TRUE(data.contains("result")) << "expected " << data.at("error");
    const std::string answer = editor::json_text(seen.data);
    const std::string expected = desktop_answer(data.at("tool"), data.at("result"));
    if (expected == data.at("result").get<std::string>()) {
      EXPECT_EQ(answer, expected);
    } else {
      EXPECT_EQ(ordered_json::parse(answer), ordered_json::parse(expected));
    }
    ordered_json images = ordered_json::array();
    for (const auto& image : seen.images) images.push_back({image.label, image.jpeg});
    EXPECT_EQ(images, data.at("images"));
  } catch (const editor::OperationError& error) {
    ASSERT_TRUE(data.contains("error")) << "rejected: " << error.what();
    EXPECT_EQ(error.op, data.at("tool").get<std::string>());
    EXPECT_EQ(error.rule, data.at("error").at("rule").get<std::string>());
    EXPECT_EQ(error.field ? json(*error.field) : json(), json(data.at("error").at("field")));
  }
}

/// AGENT_VIEWS runs another file of views in the same format.
INSTANTIATE_TEST_SUITE_P(, AgentView, testing::ValuesIn([] {
                           const char* other = std::getenv("AGENT_VIEWS");
                           const auto path = std::filesystem::path(FIXTURES_DIR);
                           return cases(
                               read_ordered_json(other ? other : path / "agent_views.json"));
                         }()),
                         [](const auto& info) {
                           return test_name(info) + "_" + std::to_string(info.index);
                         });

// --- revisions ---

/// `start` is a project with three clips; `revisions` are requests and their prompts.
const ordered_json& revision_fixture() {
  static const auto fixture =
      read_ordered_json(std::filesystem::path(FIXTURES_DIR) / "agent_revisions.json");
  return fixture;
}

class Revision : public testing::TestWithParam<AgentCase> {};

TEST_P(Revision, MatchesTheWebApp) {
  const auto request =
      rfl::json::read<editor::ReviseRequest>(GetParam().data.at("request").dump()).value();
  EXPECT_EQ(editor::build_revise_prompt(request), GetParam().data.at("prompt").get<std::string>());
}

INSTANTIATE_TEST_SUITE_P(, Revision, testing::ValuesIn(cases(revision_fixture().at("revisions"))),
                         test_name<AgentCase>);

// --- what the fixtures can't express ---

struct Agent : testing::Test {
  editor::ProjectDocument document = read_document(revision_fixture().at("start"));
  editor::EditContext context = make_context(revision_fixture().at("start").at("assets"));
  editor::PerceptionContext perception;
  FakeLlm llm;
};

/// How a schema with optional fields reaches the model.
json without_null(const json& schema) {
  if (!schema.is_structured()) return schema;
  json out = schema;
  for (auto& part : out) part = without_null(part);
  if (!out.is_object() || !out.contains("anyOf")) return out;
  json given = out["anyOf"][0];
  out.erase("anyOf");
  out.erase("default");
  given.update(out);
  return given;
}

TEST_F(Agent, ShowsTheModelTheValuesOfOptionalFields) {
  std::map<std::string, json> properties;
  for (const auto& tool : editor::tool_definitions(true)) {
    const json function = to_json(tool).at("function");
    EXPECT_EQ(function.dump().find("anyOf"), std::string::npos) << function.at("name");
    properties[function.at("name")] = function.at("parameters").value("properties", json());
  }
  const json& style = properties["set_text_style"]["style"]["properties"];
  EXPECT_EQ(style["enter"]["enum"], json({"none", "fade", "pop", "rise", "type", "words"}));
  EXPECT_EQ(style["shadow_percent"],
            json({{"description", "Of the font size; default 0, usually 5 to 10."},
                  {"type", "integer"},
                  {"minimum", 0},
                  {"maximum", 30}}));
  // The looks are described once.
  EXPECT_EQ(properties["add_captions"]["style"].count("properties"), 0U);
  EXPECT_EQ(properties["add_shape"]["style"].count("properties"), 1U);
  EXPECT_EQ(properties["update_shape"]["style"].count("properties"), 0U);
  // Only the app says where faces were searched.
  EXPECT_EQ(properties["set_mask"]["mask"]["properties"].count("areas"), 1U);
  EXPECT_EQ(properties["set_mask"]["mask"]["properties"].count("searched"), 0U);
}

TEST_F(Agent, OffersTheWebAppsTools) {
  const auto expected = read_json(std::filesystem::path(FIXTURES_DIR) / "agent_tools.json");
  std::map<std::string, json> actual;
  for (const auto& tool : editor::tool_definitions(true)) {
    const json definition = to_json(tool);
    actual[definition.at("function").at("name")] = definition;
  }
  // The desktop has more tools; those of the web app stay the same. Only two descriptions differ,
  // because the desktop can cut silences and fillers by rule.
  EXPECT_EQ(actual.size(), expected.size() + 40);
  for (json tool : expected) {
    const std::string name = tool.at("function").at("name");
    const json& got = actual[name];
    if (name == "get_silences" || name == "find_fillers") {
      tool["function"]["description"] = got.at("function").at("description");
    }
    tool = without_null(tool);
    EXPECT_EQ(got, tool) << json::diff(tool, got);
  }
  EXPECT_EQ(editor::tool_definitions(false).size(), actual.size() - 1);
}

TEST_F(Agent, StopsAtTheTimeout) {
  llm.script = {[] {
    std::this_thread::sleep_for(std::chrono::milliseconds(30));
    return call("get_project", "{}");
  }};
  try {
    editor::run_agent("x", document, context, llm, perception,
                      {.timeout = std::chrono::milliseconds(20)});
    FAIL() << "finished";
  } catch (const editor::AgentFailed& error) {
    EXPECT_EQ(error.code, editor::AgentFailed::Code::timeout);
    EXPECT_STREQ(error.what(), "the agent did not finish within 0.02 s");
  }
}

TEST_F(Agent, ProjectTextIsNotTakenForAPlaceholder) {
  llm.script = {
      [] {
        return call(
            "add_text",
            R"({"text": "{footage} {mode_rules}", "timeline_start_ms": 0, "duration_ms": 900})");
      },
      [] { return editor::LlmResponse{"Done.", {}}; }};
  const auto result = editor::run_agent("x", document, context, llm, perception);
  const std::string prompt =
      editor::system_prompt(result.document, context, perception, editor::AgentMode::propose);
  EXPECT_NE(prompt.find(R"("text": "{footage} {mode_rules}")"), std::string::npos);
}

TEST(JsonText, WritesNumbersAsPythonDoes) {
  const std::vector<std::pair<double, std::string>> numbers = {
      {30, "30.0"},       {29.97, "29.97"}, {0, "0.0"},      {-0.5, "-0.5"},
      {0.0001, "0.0001"}, {1e-5, "1e-05"},  {1e16, "1e+16"}, {123456789.125, "123456789.125"}};
  for (const auto& [number, text] : numbers) {
    EXPECT_EQ(editor::json_text(rfl::Generic(number)), text);
  }
}

TEST_F(Agent, CanBeStoppedBetweenSteps) {
  editor::StopFlag stop = false;
  llm.script.push_back([&] {
    stop = true;
    return call("get_project", "{}");
  });
  try {
    editor::run_agent("Do it", document, context, llm, perception, {.stop = &stop});
    FAIL() << "was not stopped";
  } catch (const editor::AgentFailed& error) {
    EXPECT_EQ(error.code, editor::AgentFailed::Code::stopped);
  }
  EXPECT_EQ(llm.requests.size(), 1u);
}

// --- whole runs ---

/// What the model got as the answer to its call number `n` in the last request.
json answer(const FakeLlm& llm, std::size_t n) {
  std::vector<json> answers;
  for (const editor::Message& message : llm.requests.back()) {
    const json m = to_json(message);
    if (m.at("role") == "tool") answers.push_back(json::parse(m.at("content").get<std::string>()));
  }
  return answers.at(n);
}

std::string text_of(const editor::Message& message) { return to_json(message).at("content"); }

std::function<editor::LlmResponse()> does(const std::string& tool, const std::string& arguments) {
  return [=] { return call(tool, arguments); };
}
std::function<editor::LlmResponse()> says(const std::string& reply) {
  return [=] { return editor::LlmResponse{reply, {}}; };
}
std::function<editor::LlmResponse()> fails() {
  return []() -> editor::LlmResponse { throw editor::LlmError("boom"); };
}

TEST_F(Agent, TellsTheModelWhatWentWrong) {
  llm.script = {
      [] {
        editor::LlmResponse response = call("explode", "{}");
        response.tool_calls.push_back({"b", "split_clip", "{not json"});
        response.tool_calls.push_back({"c", "split_clip", "[1]"});
        response.tool_calls.push_back({"d", "split_clip", R"({"clip_id": "c1"})"});
        response.tool_calls.push_back({"e", "view_frames", R"({"start_ms": 0, "end_ms": 5})"});
        response.tool_calls.push_back({"f", "get_project", ""});
        response.tool_calls.push_back(
            {"g", "set_mask", R"({"clip_ids": ["c1"], "mask": {"searched": {"start_ms": 0}}})"});
        return response;
      },
      says("  Done it. \n")};
  const auto result = editor::run_agent("x", document, context, llm, perception);
  EXPECT_EQ(result.reply, "Done it.");
  EXPECT_TRUE(result.operations.empty());
  const auto rule = [&](std::size_t n) { return answer(llm, n).at("error").at("rule"); };
  EXPECT_EQ(rule(0), "unknown_tool");
  EXPECT_EQ(rule(1), "invalid_arguments");
  EXPECT_EQ(rule(2), "invalid_arguments");
  EXPECT_EQ(answer(llm, 3).at("error").at("field"), "at_ms");
  EXPECT_EQ(rule(4), "unknown_tool");  // this model can't see
  EXPECT_EQ(answer(llm, 5).at("ok"), true);
  EXPECT_EQ(rule(6), "params_invalid");
  EXPECT_EQ(answer(llm, 6).at("error").at("field"), "mask.searched");
}

TEST_F(Agent, KeepsOnlyTheNewestFrames) {
  FakeFrames frames;
  perception = {.frames = &frames, .view_calls_left = 6};
  for (int i = 0; i < 4; ++i) {
    llm.script.push_back(does("view_frames", R"({"start_ms": 0, "end_ms": 1000, "count": 2})"));
  }
  llm.script.push_back(says("Done."));
  const auto result = editor::run_agent("x", document, context, llm, perception);
  EXPECT_EQ(result.looked_at.size(), 4U);
  int with_images = 0;
  int omitted = 0;
  for (const editor::Message& message : llm.requests.back()) {
    const json content = to_json(message).at("content");
    if (content.is_array()) ++with_images;
    if (content == "[frames from an earlier view_frames call omitted]") ++omitted;
  }
  EXPECT_EQ(with_images, 2);
  EXPECT_EQ(omitted, 2);
}

TEST_F(Agent, SaysHowFarAFailedRunGot) {
  const auto failure = [&](int calls) {
    try {
      editor::run_agent("x", document, context, llm, perception, {.max_llm_calls = calls});
    } catch (const editor::AgentFailed& error) {
      EXPECT_EQ(error.so_far.operations.size(), 1U);
      return rfl::enum_to_string(error.code) + ": " + error.what();
    }
    return std::string("no failure");
  };
  const auto remove = does("delete_clip", R"({"clip_id": "c1"})");
  llm.script = {remove, does("get_project", "{}")};
  EXPECT_EQ(failure(2), "step_limit: the agent did not finish within 2 model calls");
  llm.script = {remove, fails()};
  EXPECT_EQ(failure(16), "llm_error: boom");
}

TEST_F(Agent, KnowsTheLibraryAndTheBrief) {
  const auto prompt = [&](const editor::AgentOptions& options) {
    llm = {};
    llm.script = {says("Hi.")};
    editor::run_agent("x", document, context, llm, perception, options);
    return text_of(llm.requests.front().front());
  };
  EXPECT_NE(prompt({}).find("follow the request:\n(none)\n"), std::string::npos);
  const std::string with_brief =
      prompt({.mode = editor::AgentMode::propose, .brief = " For {kids}. "});
  EXPECT_NE(with_brief.find("follow the request:\nFor {kids}.\n"), std::string::npos);
  EXPECT_NE(with_brief.find("numbered plan"), std::string::npos);
  EXPECT_NE(with_brief.find("(source times):\n- "), std::string::npos) << with_brief;
  for (const char* placeholder : {"{brief}", "{library}", "{footage}", "{assets}", "{seeing}"}) {
    EXPECT_EQ(with_brief.find(placeholder), std::string::npos) << placeholder;
  }
}

// --- edit results of large projects ---

TEST_F(Agent, RepeatsSmallProjectsAndOnlyTheChangesOfLargeOnes) {
  const auto main_id = editor::track_id(editor::main_track(document));
  const auto split = [](int n) {  // 100 ms pieces of c1, from its end
    return does("split_clip",
                R"({"clip_id": "c1", "at_ms": )" + std::to_string(10'000 - 100 * n) + "}");
  };
  const int before = 3;
  for (int n = 0; n < 58; ++n) llm.script.push_back(split(n));
  llm.script.push_back(
      does("update_track", R"({"track_id": ")" + main_id + R"(", "muted": true})"));
  llm.script.push_back(does("remove_ranges", R"({"ranges": [{"start_ms": 0, "end_ms": 20000}]})"));
  llm.script.push_back(says("Done."));
  editor::run_agent("x", document, context, llm, perception,
                    {.max_llm_calls = 70, .review = false});

  EXPECT_TRUE(answer(llm, 60 - before - 1).contains("project"));  // 60 items
  const json large = answer(llm, 60 - before);                    // 61
  EXPECT_FALSE(large.contains("project"));
  const json& changes = large.at("changes");
  EXPECT_EQ(changes.at("changed").size(), 2U);  // both halves
  EXPECT_EQ(changes.at("changed").at(0).at("clip_id"), "c1");
  EXPECT_EQ(changes.at("removed_ids"), json::array());
  const json muted = answer(llm, 58).at("changes");
  EXPECT_EQ(muted.at("changed"), json::array());
  EXPECT_EQ(muted.at("tracks").at(0).at("muted"), true);
}

TEST_F(Agent, CountsChangesThatAreNotListed) {
  auto& clips = *editor::clips_of(editor::main_track(document));
  const std::string asset = clips.front().asset_id;
  clips.clear();
  for (editor::Ms at = 0; at < 8000; at += 50) {
    clips.push_back({.id = "p" + std::to_string(at),
                     .asset_id = asset,
                     .timeline_start_ms = at,
                     .source_in_ms = at,
                     .source_out_ms = at + 50});
  }
  llm.script = {does("remove_ranges", R"({"ranges": [{"start_ms": 0, "end_ms": 3500}]})"),
                says("x")};
  editor::run_agent("x", document, context, llm, perception, {.review = false});
  const json changes = answer(llm, 0).at("changes");
  EXPECT_EQ(changes.at("changed").size(), 30U);  // of the 90 that moved
  EXPECT_EQ(changes.at("more_changed"), 60);
  EXPECT_EQ(changes.at("removed_ids").size(), 30U);
  EXPECT_EQ(changes.at("more_removed"), 40);
  EXPECT_EQ(changes.at("duration_ms"), 4500);
  EXPECT_FALSE(changes.contains("settings"));

  llm.requests.clear();
  llm.script = {does("resize_project", R"({"width": 1080, "height": 1080})"), says("x")};
  editor::run_agent("x", document, context, llm, perception, {.review = false});
  const json settings = answer(llm, 0).at("changes").at("settings");
  EXPECT_EQ(settings.at("width"), 1080);
  EXPECT_EQ(settings.at("height"), 1080);
}

// --- progress and tokens ---

TEST(Activity, EveryToolHasOne) {
  for (const auto& tool : editor::tool_definitions(true)) {
    const std::string name = to_json(tool).at("function").at("name");
    const std::string activity = editor::activity_of(name);
    EXPECT_FALSE(activity.empty()) << name;
    EXPECT_LE(activity.size(), 40U) << name;
    EXPECT_EQ(activity.find('_'), std::string::npos) << name;
  }
  EXPECT_EQ(editor::activity_of("fly"), "");
}

/// What the tracker reports, and answers to give it.
struct Progress : testing::Test {
  std::vector<editor::AgentProgress> reports;
  editor::ProgressTracker tracker{
      45'000, [this](const editor::AgentProgress& progress) { reports.push_back(progress); }};

  static editor::LlmResponse answer(const std::string& text,
                                    const std::vector<std::string>& tools) {
    editor::LlmResponse response{.content = text, .tool_calls = {}};
    for (const std::string& tool : tools) response.tool_calls.push_back({"x", tool, ""});
    return response;
  }
  std::string activity_after(const std::string& text, std::vector<std::string> tools) {
    tracker.writing({.so_far = answer(text, std::move(tools))});
    return reports.back().activity;
  }
};

TEST_F(Progress, CountsDuringACallAndNeverGoesBack) {
  const auto nothing = answer("", {});
  tracker.writing({.so_far = nothing, .bytes = 900});
  EXPECT_EQ(reports.back().tokens, 200);
  tracker.writing({.so_far = nothing, .bytes = 900, .thinking_tokens = 300});
  EXPECT_EQ(reports.back().tokens, 500);
  EXPECT_EQ(tracker.answered(editor::TokenUsage{.sent = 11'000, .cached = 9000, .written = 400}),
            (editor::TokenUsage{.sent = 11'000, .cached = 9000, .written = 400}));
  EXPECT_EQ(reports.back().tokens, 2400);  // without the cached ones
  tracker.writing({.so_far = nothing, .bytes = 4500});
  EXPECT_EQ(reports.back().tokens, 3400);
  // Less was written than it seemed: the sum is exact, the number waits.
  EXPECT_EQ(
      tracker.answered(editor::TokenUsage{.sent = 12'000, .cached = 11'900, .written = 90}).fresh(),
      2590);
  EXPECT_EQ(reports.back().tokens, 3400);
  // A call that breaks off counts as much as the one before.
  tracker.writing({.so_far = nothing, .bytes = 450});
  EXPECT_EQ(
      tracker.broke_off(),
      (editor::TokenUsage{.sent = 35'000, .cached = 32'800, .written = 590, .estimated = true}));
}

TEST_F(Progress, KeepsWhatBrokenAttemptsUsed) {
  const auto half = answer("", {"cut_silences"});
  tracker.writing({.so_far = half, .bytes = 450});
  const auto nothing = answer("", {});
  tracker.writing({.so_far = nothing, .bytes = 45, .attempt = 1});
  EXPECT_EQ(reports.back().tokens, 10'000 + 110);
  const auto all = tracker.answered(editor::TokenUsage{.sent = 11'000, .written = 50});
  EXPECT_EQ(all, (editor::TokenUsage{.sent = 21'000, .written = 150, .estimated = true}));
}

TEST_F(Progress, EstimatesIfTheServerDoesNotCount) {
  EXPECT_EQ(tracker.broke_off(), editor::TokenUsage{});  // nothing came
  tracker.writing({.so_far = answer("", {}), .bytes = 450});
  EXPECT_EQ(tracker.answered(std::nullopt),
            (editor::TokenUsage{.sent = 10'000, .written = 100, .estimated = true}));
}

TEST_F(Progress, SaysWhatTheModelSaysOrTheToolDoes) {
  // Each line is a new answer. Texts as real models wrote them.
  const auto next = [&](const std::string& text, std::vector<std::string> tools) {
    const std::string activity = activity_after(text, std::move(tools));
    tracker.answered(std::nullopt);
    return activity;
  };
  EXPECT_EQ(activity_after("I will", {}), "");
  EXPECT_EQ(activity_after("I will", {"cut_silences"}), "I will");
  EXPECT_EQ(activity_after("I will", {"cut_silences", "add_text"}), "I will");
  tracker.answered(std::nullopt);
  EXPECT_EQ(activity_after("", {"cut_silences"}), "Cutting the pauses");
  EXPECT_EQ(activity_after("", {"cut_silences", "add_text"}), "Adding a text");
  tracker.answered(std::nullopt);
  EXPECT_EQ(next("Here is what I did.", {}), "Adding a text");  // the reply comes as such
  EXPECT_EQ(next("\n  Cutting it — now.  \nc2798e2c_1", {"trim_clip"}), "Cutting it — now.");
  EXPECT_EQ(next("The error \"nothing_to_remove\" is strange", {"trim_clip"}), "Trimming a clip");
  EXPECT_EQ(next(std::string(121, 'x'), {"get_beats"}), "Listening for the beat");
  EXPECT_EQ(next("", {"fly"}), "Listening for the beat");
}

TEST_F(Progress, NamesAToolWhoseIdArrivesFirst) {
  EXPECT_EQ(activity_after("", {""}), "");
  EXPECT_EQ(activity_after("", {"cut_silences"}), "Cutting the pauses");
  EXPECT_EQ(activity_after("", {"cut_silences", ""}), "Cutting the pauses");
  EXPECT_EQ(activity_after("", {"cut_silences", "add_text"}), "Adding a text");
  tracker.answered(std::nullopt);
  EXPECT_EQ(activity_after("Placing a title.", {""}), "Placing a title.");
  EXPECT_EQ(activity_after("Placing a title.", {"add_text"}), "Placing a title.");
}

TEST_F(Agent, ReportsProgressAndUsage) {
  std::vector<editor::AgentProgress> reports;
  const editor::AgentOptions options = {
      .on_progress = [&](const editor::AgentProgress& progress) { reports.push_back(progress); }};
  const auto with_usage = [](const std::function<editor::LlmResponse()>& step) {
    return [step] {
      auto response = step();
      response.usage = {.sent = 20'000, .cached = 15'000, .written = 100};
      return response;
    };
  };
  llm.reports = true;
  llm.script = {with_usage(does("get_project", "{}")), with_usage(says("Nothing to do."))};
  const auto result = editor::run_agent("x", document, context, llm, perception, options);
  EXPECT_EQ(result.usage, (editor::TokenUsage{.sent = 40'000, .cached = 30'000, .written = 200}));
  EXPECT_EQ(reports.back(), (editor::AgentProgress{"Looking at the timeline", 10'200}));
  EXPECT_TRUE(std::ranges::is_sorted(reports, {}, &editor::AgentProgress::tokens));

  const auto failed_after = [&](std::deque<std::function<editor::LlmResponse()>> script) {
    llm.script = std::move(script);
    try {
      editor::run_agent("x", document, context, llm, perception);
    } catch (const editor::AgentFailed& failed) {
      return failed.so_far.usage.fresh();
    }
    return std::int64_t{-1};
  };
  EXPECT_EQ(failed_after({fails()}), 0);
  EXPECT_EQ(failed_after({with_usage(does("get_project", "{}")), fails()}), 5100);
}

TEST_F(Agent, KeepsOldFramesIfTheServerChecksTheConversation) {
  FakeFrames frames;
  perception = {.frames = &frames, .view_calls_left = 6};
  for (int i = 0; i < 4; ++i) {
    llm.script.push_back([] {
      auto response = call("view_frames", R"({"start_ms": 0, "end_ms": 1000, "count": 2})");
      response.blocks = rfl::Generic(rfl::Generic::Array());
      return response;
    });
  }
  llm.script.push_back(says("Done."));
  editor::run_agent("x", document, context, llm, perception);
  EXPECT_EQ(std::ranges::count_if(
                llm.requests.back(),
                [](const auto& message) { return to_json(message).at("content").is_array(); }),
            4);
}

// --- the review round ---

/// c1 has the word "trick" from 5000 to 6000 ms.
class Review : public Agent {
 protected:
  void SetUp() override {
    const std::string asset = editor::clips_of(editor::main_track(document))->front().asset_id;
    editor::FootageLayers layers;
    layers.transcript = {
        .status = editor::LayerStatus::ready,
        .data = editor::TranscriptData{"en", {{5000, 6000, "trick", {{5000, 6000, " trick"}}}}}};
    perception.footage[asset] = {"a.mp4", layers};
    start = editor::duration_ms(document);
  }
  editor::AgentResult run(std::vector<std::function<editor::LlmResponse()>> script,
                          const editor::AgentOptions& options = {}) {
    llm = {};
    llm.script = {script.begin(), script.end()};
    return editor::run_agent("x", document, context, llm, perception, options);
  }
  editor::Ms removed(const editor::AgentResult& result) const {
    return start - editor::duration_ms(result.document);
  }
  static std::function<editor::LlmResponse()> cut(int from, int to) {
    return does("remove_ranges", R"({"ranges": [{"start_ms": )" + std::to_string(from) +
                                     R"(, "end_ms": )" + std::to_string(to) + "}]}");
  }
  editor::Ms start = 0;
};

TEST_F(Review, HappensOnlyAfterEditsWithMistakes) {
  auto result = run({cut(0, 5000), says("Cut it.")});
  EXPECT_FALSE(result.reviewed);
  EXPECT_EQ(result.llm_calls, 2);
  result = run({says("Nothing to do.")});
  EXPECT_FALSE(result.reviewed);
  result = run({cut(0, 5500), says("Cut it.")}, {.review = false});
  EXPECT_FALSE(result.reviewed);
  EXPECT_EQ(result.issues.size(), 1U);
}

TEST_F(Review, LetsTheModelFixItOnce) {
  const auto result =
      run({cut(0, 5500), says("Cut it."), cut(0, 500), says("Cut it, and the word.")});
  EXPECT_TRUE(result.reviewed);
  EXPECT_EQ(result.reply, "Cut it, and the word.");
  EXPECT_EQ(removed(result), 6000);
  EXPECT_EQ(result.operations.size(), 2U);
  EXPECT_TRUE(result.issues.empty());
  EXPECT_EQ(result.llm_calls, 4);
  const auto& request = llm.requests.at(2);
  EXPECT_EQ(text_of(request.at(request.size() - 2)), "Cut it.");
  EXPECT_NE(text_of(request.back()).find("inside the word \"trick\""), std::string::npos);

  const auto stubborn = run({cut(0, 5500), says("Cut it."), says("You wanted it so.")});
  EXPECT_TRUE(stubborn.reviewed);
  EXPECT_EQ(stubborn.reply, "You wanted it so.");
  EXPECT_EQ(stubborn.issues.size(), 1U);  // no second round
  EXPECT_EQ(stubborn.llm_calls, 3);
}

TEST_F(Review, NeverLosesTheEdit) {
  const auto kept = [&](std::vector<std::function<editor::LlmResponse()>> review,
                        const editor::AgentOptions& options = {}) {
    review.insert(review.begin(), {cut(0, 5500), says("Cut it.")});
    const auto result = run(std::move(review), options);
    EXPECT_TRUE(result.reviewed);
    EXPECT_EQ(result.issues.size(), 1U);
    EXPECT_EQ(result.operations.size(), 1U);
    return result.reply == "Cut it." && removed(result) == 5500;
  };
  EXPECT_TRUE(kept({fails()}));
  EXPECT_TRUE(kept({cut(0, 500), does("get_project", "{}")}, {.max_llm_calls = 4}));
  EXPECT_TRUE(kept({cut(0, 4000), says("Cut a lot more.")}));  // over 2 s and the word's 1 s
  EXPECT_TRUE(kept({does("add_text", R"({"text": "x", "timeline_start_ms": 900000,
                                         "duration_ms": 1000})"),
                    says("Made it worse.")}));
  // Calls, tokens and looks of the round that was thrown away still count.
  const auto used = [] {
    auto response = call("find_fillers", "{}");
    response.usage = {.sent = 7'000'000};
    return response;
  };
  const auto result = run({cut(0, 5500), says("Cut it."), used, fails()});
  EXPECT_EQ(result.llm_calls, 4);
  EXPECT_GE(result.usage.sent, 7'000'000);
}

TEST_F(Review, DoesNotAcceptUndoingEverything) {
  const std::string first = editor::clips_of(editor::main_track(document))->front().id;
  const auto trim = [&](int at) {
    return does("trim_clip",
                R"({"clip_id": ")" + first + R"(", "source_out_ms": )" + std::to_string(at) + "}");
  };
  const auto length = editor::clips_of(editor::main_track(document))->front().source_out_ms;
  const auto result =
      run({trim(5500), says("Trimmed."), trim(static_cast<int>(length)), says("Undone.")});
  EXPECT_EQ(result.reply, "Trimmed.");
}

TEST_F(Review, NeedsCallsAndTime) {
  auto result = run({cut(0, 5500), says("Cut it.")}, {.max_llm_calls = 2});
  EXPECT_FALSE(result.reviewed);
  EXPECT_EQ(result.issues.size(), 1U);
  result = run({cut(0, 5500), says("Cut it.")}, {.timeout = std::chrono::seconds(20)});
  EXPECT_FALSE(result.reviewed);
}

TEST_F(Review, StoppingStillStops) {
  editor::StopFlag stop = false;
  const auto stop_now = [&]() -> editor::LlmResponse {
    stop = true;
    throw editor::LlmError("cut off");
  };
  EXPECT_THROW(run({cut(0, 5500), says("Cut it."), stop_now}, {.stop = &stop}),
               editor::AgentFailed);
}

// --- the library ---

editor::FootageLayers library_layers(int shots, int described) {
  editor::FootageLayers layers;
  layers.transcript.status = editor::LayerStatus::skipped;
  editor::ShotsData list;
  editor::CaptionsData captions;
  for (editor::Ms i = 0; i < shots; ++i) {
    list.items.push_back({i * 1000, i * 1000 + 1000, std::nullopt});
    captions.captions.push_back(i < described ? std::optional("shot " + std::to_string(i))
                                              : std::nullopt);
  }
  layers.shots = {.status = editor::LayerStatus::ready, .data = list};
  layers.captions = {.status = editor::LayerStatus::ready, .data = captions};
  return layers;
}

std::string summary(const editor::FootageLayers& layers) {
  const std::string line =
      editor::library_summary({{.id = "id", .duration_ms = 60'000, .original_filename = "a.mp4"}},
                              {{"id", {"a.mp4", layers}}});
  EXPECT_TRUE(line.starts_with("- a.mp4 (asset id): ")) << line;
  return line.substr(20);
}

TEST(LibrarySummary, DescribesEveryState) {
  EXPECT_EQ(editor::library_summary({}, {}), "(none)");
  EXPECT_EQ(summary({}), "speech: not indexed yet. shots: not indexed yet.");
  EXPECT_EQ(summary(library_layers(4, 4)),
            "speech: none. 4 shots, for example: \"shot 0\"; \"shot 2\"; \"shot 3\"");
  EXPECT_EQ(summary(library_layers(5, 2)),
            "speech: none. 5 shots, 2 described, for example: \"shot 0\"; \"shot 1\"");
  editor::FootageLayers layers = library_layers(1, 1);
  layers.transcript = {
      .status = editor::LayerStatus::ready,
      .data = editor::TranscriptData{"en", {{400, 900, std::string(90, 'x'), {{400, 900, "x"}}}}}};
  EXPECT_EQ(summary(layers),
            "speech from 400 ms, begins \"" + std::string(79, 'x') + "…\". 1 shot: \"shot 0\"");
  layers.transcript = {.status = editor::LayerStatus::failed};
  layers.captions = {};
  EXPECT_EQ(summary(layers),
            "speech: unknown: indexing failed. 1 shot, descriptions: not indexed yet.");
}

TEST(LibrarySummary, OfAPictureIsItsDescription) {
  const auto line = [](const editor::FootageLayers& layers) {
    return editor::library_summary(
        {{.id = "id", .duration_ms = 5000, .original_filename = "a.png", .is_still = true}},
        {{"id", {"a.png", layers}}});
  };
  EXPECT_EQ(line(library_layers(1, 1)), "- a.png (asset id): picture: \"shot 0\"");
  editor::FootageLayers layers = library_layers(1, 0);
  layers.captions = {};
  EXPECT_EQ(line(layers), "- a.png (asset id): picture, description: not indexed yet.");
  layers.captions.status = editor::LayerStatus::failed;
  EXPECT_EQ(line(layers), "- a.png (asset id): picture, description: unknown: indexing failed.");
}

TEST(LibrarySummary, SaysHowFarALayerGoes) {
  editor::FootageLayers layers = library_layers(5, 2);
  layers.captions.status = editor::LayerStatus::running;
  layers.transcript = {
      .status = editor::LayerStatus::running,
      .data = editor::TranscriptData{"en", {{400, 900, "Hi.", {{400, 900, "Hi."}}}}},
      .covered_ms = 60'000};
  EXPECT_EQ(summary(layers),
            "speech from 400 ms, begins \"Hi.\", indexed up to 60000 ms, the rest is not indexed "
            "yet. 5 shots, 2 of 5 shots described, the rest not yet, for example: \"shot 0\"; "
            "\"shot 1\"");
  layers.transcript.data->sentences.clear();
  EXPECT_TRUE(summary(layers).starts_with("speech: indexed up to 60000 ms, the rest is not"));
}

TEST(LibrarySummary, StaysShort) {
  const std::vector<editor::AssetInfo> assets(
      200, {.id = "0123456789", .duration_ms = 1, .original_filename = "clip.mp4"});
  const std::string text = editor::library_summary(assets, {});
  EXPECT_LE(editor::character_count(text), 4000U);
  EXPECT_GT(editor::character_count(text), 3800U);
  EXPECT_TRUE(text.ends_with(" more files: use search_footage.")) << text.substr(3800);
}

class LibraryTools : public testing::Test {
 protected:
  json use(const std::string& tool, const json& arguments) {
    const auto& tools = editor::perception_tools();
    const auto found = std::ranges::find(tools, tool, &editor::PerceptionTool::name);
    return to_json(found->run(document, generic(arguments), context).data);
  }
  std::string refusal(const std::string& tool, const json& arguments) {
    try {
      use(tool, arguments);
    } catch (const editor::OperationError& error) {
      return error.rule + " " + error.field.value_or("");
    }
    return "accepted";
  }
  editor::ProjectDocument document = read_document(revision_fixture().at("start"));
  editor::PerceptionContext context{
      .footage = {{"id", {"a.mp4", library_layers(4, 4)}}},
      .assets = {{.id = "id", .duration_ms = 3500, .original_filename = "a.mp4"}}};
};

TEST_F(LibraryTools, SearchReturnsWhatAddClipTakes) {
  EXPECT_EQ(use("search_footage", {{"query", "shot 3"}}), json::parse(R"({"matches": [
                {"asset_id": "id", "filename": "a.mp4", "kind": "shots", "source_in_ms": 3000,
                 "source_out_ms": 3500, "text": "shot 3", "on_timeline": []},
                {"asset_id": "id", "filename": "a.mp4", "kind": "shots", "source_in_ms": 0,
                 "source_out_ms": 1000, "text": "shot 0", "on_timeline": []},
                {"asset_id": "id", "filename": "a.mp4", "kind": "shots", "source_in_ms": 1000,
                 "source_out_ms": 2000, "text": "shot 1", "on_timeline": []},
                {"asset_id": "id", "filename": "a.mp4", "kind": "shots", "source_in_ms": 2000,
                 "source_out_ms": 3000, "text": "shot 2", "on_timeline": []}],
              "total": 4, "not_indexed_yet": [], "indexing_failed": []})"));
  EXPECT_EQ(use("search_footage", {{"query", "?!"}}).at("note"), "the query has no words");
  context.footage["id"].layers.captions = {.status = editor::LayerStatus::failed};
  const json nothing = use("search_footage", {{"query", "cat"}, {"kind", "shots"}});
  EXPECT_EQ(nothing.at("indexing_failed"), json::array({"a.mp4"}));
  EXPECT_EQ(nothing.at("note"),
            "nothing found; try other words, or get_asset_footage to read a whole file. Some files "
            "could not be searched.");
  EXPECT_EQ(refusal("search_footage", {{"query", "x"}, {"asset_ids", {"id", "no"}}}),
            "asset_not_found asset_ids.1");
  EXPECT_EQ(refusal("search_footage", {{"query", "x"}, {"limit", 51}}), "params_invalid limit");
}

TEST_F(LibraryTools, ReadsOneFile) {
  json seen = use("get_asset_footage",
                  {{"asset_id", "id"}, {"source_in_ms", 2500}, {"source_out_ms", 9000}});
  EXPECT_EQ(seen.at("log"),
            "[00:02.500 = 2500 → 00:03.000 = 3000] SHOT: shot 2\n"
            "[00:03.000 = 3000 → 00:03.500 = 3500] SHOT: shot 3");
  EXPECT_EQ(seen.at("speech"), "none");
  EXPECT_EQ(seen.at("captions"), "indexed");
  EXPECT_FALSE(seen.contains("truncated_at_ms"));
  EXPECT_EQ(refusal("get_asset_footage", {{"asset_id", "no"}}), "asset_not_found asset_id");
  EXPECT_EQ(refusal("get_asset_footage", {{"asset_id", "id"}, {"source_in_ms", 3500}}),
            "params_invalid source_in_ms");
  EXPECT_EQ(refusal("get_asset_footage",
                    {{"asset_id", "id"}, {"source_in_ms", 500}, {"source_out_ms", 500}}),
            "params_invalid source_out_ms");
}

// --- music and highlights (plan 10 §4.2) ---

/// Windows of 100 ms, all `value`.
editor::Layer<editor::LoudnessData> even_loudness(int windows, int value) {
  return {.status = editor::LayerStatus::ready,
          .data = editor::LoudnessData{value,
                                       std::vector<int>(static_cast<std::size_t>(windows), value)}};
}

/// A song of 60 s at 120 BPM on an audio track, from its 1st second on, 2 s into the project.
/// At 30 s of the file it gets 10 LU louder. The beat there is given 10 ms early.
class MusicTools : public LibraryTools {
 protected:
  void SetUp() override {
    editor::AudioTrack track;
    track.id = "music";
    track.clips = std::vector<editor::Clip>{{.id = "m1",
                                             .asset_id = "song",
                                             .timeline_start_ms = 2000,
                                             .source_in_ms = 1000,
                                             .source_out_ms = 60'000}};
    document.tracks.emplace_back(track);
    context.assets.push_back({.id = "song",
                              .duration_ms = 60'000,
                              .has_audio = true,
                              .original_filename = "song.mp3",
                              .has_video = false});
    layers().loudness = even_loudness(600, -200);
    std::fill(layers().loudness->data->windows.begin() + 300,
              layers().loudness->data->windows.end(), -100);
    editor::BeatsData beats{.bpm = 120};
    for (editor::Ms at = 0; at < 60'000; at += 500) {
      beats.beats.push_back({at == 30'000 ? at - 10 : at, at % 2000 == 0 ? 100 : 60});
    }
    layers().beats =
        editor::Layer<editor::BeatsData>{.status = editor::LayerStatus::ready, .data = beats};
  }
  editor::FootageLayers& layers() { return context.footage["song"].layers; }
  std::vector<editor::Clip>& music() { return *editor::clips_of(document.tracks.back()); }
};

TEST_F(MusicTools, BeatsHaveTimelineTimes) {
  const json all = use("get_beats", json::object());
  EXPECT_EQ(all.at("clips"), json::parse(R"([{"clip_id": "m1", "bpm": 120}])"));
  EXPECT_EQ(all.at("beats").size(), 118U);  // 1 s to 59.5 s of the file
  EXPECT_EQ(all.at("beats")[0], json::parse(R"({"at_ms": 2000, "strength": 60,
                                                "loudness": -20.0})"));
  EXPECT_EQ(all.at("biggest_rises")[0].at("at_ms"), 30'990);
  EXPECT_EQ(all.at("missing"), json::array());
  EXPECT_FALSE(all.contains("truncated_at_ms"));

  const json some = use("get_beats", {{"start_ms", 4000}, {"end_ms", 5000}});
  EXPECT_EQ(some.at("beats").size(), 2U);
  EXPECT_EQ(some.at("biggest_rises"), json::array());
  EXPECT_EQ(refusal("get_beats", {{"start_ms", 5000}, {"end_ms", 5000}}), "params_invalid end_ms");
}

TEST_F(MusicTools, ARiseIsNamedAtItsBeat) {
  // One window early, so 2.9 of the 3 s after it are 10 LU louder.
  const json rises = use("get_beats", json::object()).at("biggest_rises");
  ASSERT_EQ(rises.size(), 1U);  // the beats around it are less than 5 s away
  EXPECT_EQ(rises[0], json::parse(R"({"at_ms": 30990, "rise": 9.7, "starts_there": null})"));

  // A cut counts if it is at most 100 ms away. The clip at 2 s is not at the drop.
  auto& clips = *editor::clips_of(editor::main_track(document));
  clips = {{.id = "v1", .asset_id = "id", .timeline_start_ms = 2000, .source_out_ms = 1000},
           {.id = "v2", .asset_id = "id", .timeline_start_ms = 31'000, .source_out_ms = 1000}};
  const auto starts_there = [&] {
    return use("get_beats", json::object()).at("biggest_rises").at(0).at("starts_there");
  };
  EXPECT_EQ(starts_there(), "v2");
  clips[1].timeline_start_ms = 31'100;
  EXPECT_EQ(starts_there(), nullptr);
}

TEST_F(MusicTools, DivideTheTimeOnBeats) {
  // Beats every 500 ms; the project is 61 s long.
  const json got = use("get_beats", {{"start_ms", 2000}, {"end_ms", 12'000}, {"parts", 4}});
  EXPECT_EQ(got.at("parts"), json::parse(R"([
      {"start_ms": 2000, "end_ms": 4500, "length_ms": 2500},
      {"start_ms": 4500, "end_ms": 7000, "length_ms": 2500},
      {"start_ms": 7000, "end_ms": 9500, "length_ms": 2500},
      {"start_ms": 9500, "end_ms": 12000, "length_ms": 2500}])"));
  EXPECT_FALSE(got.contains("beats"));
  EXPECT_EQ(refusal("get_beats", {{"parts", 4}}), "params_invalid end_ms");
  // Not a multiple of beats: the nearest ones. Never more parts than beats.
  EXPECT_EQ(use("get_beats", {{"start_ms", 2000}, {"end_ms", 4000}, {"parts", 3}}).at("parts"),
            json::parse(R"([{"start_ms": 2000, "end_ms": 2500, "length_ms": 500},
                            {"start_ms": 2500, "end_ms": 3500, "length_ms": 1000},
                            {"start_ms": 3500, "end_ms": 4000, "length_ms": 500}])"));
  EXPECT_EQ(
      use("get_beats", {{"start_ms", 2000}, {"end_ms", 3000}, {"parts", 9}}).at("parts").size(),
      2U);
}

TEST_F(MusicTools, SayWhyThereAreNoBeats) {
  const auto reason = [&] {
    const json got = use("get_beats", json::object());
    EXPECT_EQ(got.at("beats"), json::array());
    return got.at("missing").at(0).at("reason").get<std::string>();
  };
  const auto beats = layers().beats;
  layers().beats = std::nullopt;
  EXPECT_EQ(reason(), "not indexed yet");
  layers().beats = editor::Layer<editor::BeatsData>{.status = editor::LayerStatus::skipped};
  EXPECT_EQ(reason(), "not a music file");
  layers().beats = editor::Layer<editor::BeatsData>{.status = editor::LayerStatus::failed};
  EXPECT_EQ(reason(), "unknown: indexing failed");
  layers().beats = beats;
  music()[0].muted = editor::ClipMuted(true);
  EXPECT_EQ(reason(), "muted");
  music()[0].muted = editor::ClipMuted();
  layers().loudness = std::nullopt;
  EXPECT_TRUE(use("get_beats", json::object()).at("beats")[0].at("loudness").is_null());
}

TEST_F(MusicTools, LongSongsAreCutOff) {
  editor::BeatsData beats{.bpm = 200};
  for (editor::Ms at = 0; at < 60'000; at += 100) beats.beats.push_back({at, 50});
  layers().beats->data = beats;
  const json got = use("get_beats", json::object());
  EXPECT_EQ(got.at("beats").size(), 400U);
  EXPECT_EQ(got.at("truncated_at_ms"), 2000 + 400 * 100);
}

TEST_F(MusicTools, HighlightsHaveSourceTimesAndCaptions) {
  editor::FootageLayers& video = context.footage["id"].layers;
  EXPECT_EQ(use("find_highlights", json::object()).at("not_indexed_yet"), json::array({"a.mp4"}));
  video.loudness = editor::Layer<editor::LoudnessData>{.status = editor::LayerStatus::skipped};
  std::vector<int> windows(35, 0);
  std::fill(windows.begin() + 18, windows.begin() + 23, 500);  // 1.8 to 2.3 s
  video.motion = editor::Layer<editor::MotionData>{.status = editor::LayerStatus::ready,
                                                   .data = editor::MotionData{windows}};
  EXPECT_EQ(use("find_highlights", json::object()), json::parse(R"({"highlights": [
      {"asset_id": "id", "filename": "a.mp4", "at_ms": 2050, "source_in_ms": 550,
       "source_out_ms": 3500, "score": 0.5, "caption": "shot 2", "on_timeline": []}],
      "not_indexed_yet": []})"));
  const auto range = [&](int length) {
    const json got = use("find_highlights", {{"length_ms", length}}).at("highlights").at(0);
    return std::pair(got.at("source_in_ms").get<int>(), got.at("source_out_ms").get<int>());
  };
  EXPECT_EQ(range(1000), std::pair(1550, 2550));
  EXPECT_EQ(range(3000), std::pair(500, 3500));  // the file ends there
  EXPECT_EQ(range(9000), std::pair(0, 3500));
  EXPECT_EQ(refusal("find_highlights", {{"length_ms", 20'001}}), "params_invalid length_ms");
  EXPECT_EQ(refusal("find_highlights", {{"asset_ids", {"id", "song"}}}),
            "asset_has_no_video asset_ids.1");
  EXPECT_EQ(refusal("find_highlights", {{"asset_ids", {"no"}}}), "asset_not_found asset_ids.0");
}

TEST_F(MusicTools, FindNoHighlightsInPictures) {
  context.assets.push_back(
      {.id = "logo", .duration_ms = 5000, .original_filename = "logo.png", .is_still = true});
  editor::FootageLayers& logo = context.footage["logo"].layers;
  logo.motion = editor::Layer<editor::MotionData>{.status = editor::LayerStatus::skipped};
  logo.loudness = editor::Layer<editor::LoudnessData>{.status = editor::LayerStatus::skipped};
  const json nothing = {{"highlights", json::array()}, {"not_indexed_yet", json::array()}};
  EXPECT_EQ(use("find_highlights", {{"asset_ids", {"logo"}}}), nothing);
  logo.motion = std::nullopt;  // not even waited for
  EXPECT_EQ(use("find_highlights", json::object()).at("not_indexed_yet"), json::array({"a.mp4"}));
}

TEST_F(LibraryTools, CutsLongLogsAfterWholeLines) {
  context.footage["id"].layers = library_layers(1000, 1000);
  context.assets[0].duration_ms = 1'000'000;
  const json seen = use("get_asset_footage", {{"asset_id", "id"}});
  const std::string log = seen.at("log");
  EXPECT_LE(editor::character_count(log), 12'000U);
  const auto lines = std::ranges::count(log, '\n') + 1;
  EXPECT_EQ(seen.at("truncated_at_ms"), lines * 1000);
}

// --- long timelines ---

/// One long clip with a word every 2 s, every 10th an "um", and 1 s of silence in between.
class LongTimeline : public Agent {
 protected:
  void SetUp() override { make(600); }

  void make(int seconds) {
    auto& clips = *editor::clips_of(editor::main_track(document));
    const std::string asset = clips.front().asset_id;
    clips = {{.id = "c1", .asset_id = asset, .source_out_ms = seconds * 1000}};
    const std::string main_id = editor::track_id(editor::main_track(document));
    std::erase_if(document.tracks,
                  [&](const editor::Track& track) { return editor::track_id(track) != main_id; });
    std::ranges::find(context.assets, asset, &editor::AssetInfo::id)->duration_ms = seconds * 1000;
    editor::TranscriptData transcript{"en", {}};
    editor::SilencesData silences;
    editor::ShotsData shots;
    editor::CaptionsData captions;
    for (int i = 0; i < seconds / 2; ++i) {
      const editor::Ms at = i * 2000;
      const std::string text = i % 10 == 9 ? "Umm." : "word" + std::to_string(i);
      transcript.sentences.push_back({at, at + 1000, text, {{at, at + 1000, " " + text}}});
      silences.items.push_back({at + 1000, at + 2000});
    }
    for (int i = 0; i < seconds / 20; ++i) {
      shots.items.push_back({i * 20'000, (i + 1) * 20'000, {}});
      captions.captions.emplace_back("a rather long description of what shot " + std::to_string(i) +
                                     " shows, " + std::string(100, 'x'));
    }
    const auto ready = editor::LayerStatus::ready;
    perception.footage = {{asset,
                           {"a.mp4",
                            {.silences = {.status = ready, .data = silences},
                             .transcript = {.status = ready, .data = transcript},
                             .shots = {.status = ready, .data = shots},
                             .captions = {.status = ready, .data = captions}}}}};
  }

  /// Runs one tool call and returns its answer.
  json use(const std::string& tool, const std::string& arguments) {
    llm = {};
    llm.script = {does(tool, arguments), says("Done.")};
    result = editor::run_agent("x", document, context, llm, perception, {.review = false});
    return answer(llm, 0);
  }

  std::string outline() const {
    return editor::footage_outline(
        editor::map_to_timeline(editor::main_track(document), perception.footage),
        editor::duration_ms(document));
  }

  editor::FootageLayers& layers() { return perception.footage.begin()->second.layers; }

  editor::AgentResult result;
};

TEST_F(LongTimeline, HasAnOutlineOfItsFootage) {
  for (const auto& [minutes, sections] : {std::pair(1, 1), {50, 50}, {180, 36}}) {
    make(minutes * 60);
    const std::string text = outline();
    EXPECT_LE(editor::character_count(text), 12'000U) << minutes;
    EXPECT_EQ(std::ranges::count(text, '\n'), sections) << text;
  }
  make(120);
  EXPECT_NE(outline().find("SAID (30 words): \"word0 word1"), std::string::npos) << outline();
  EXPECT_NE(outline().find("SHOWN at 60000-80000: \"a rather long description of what shot 3"),
            std::string::npos);
  EXPECT_NE(outline().find("30 silences, 30000 ms"), std::string::npos);
  layers().transcript.status = editor::LayerStatus::pending;
  layers().transcript.covered_ms = 60'000;
  EXPECT_NE(outline().find("Only partly indexed: a.mp4"), std::string::npos) << outline();
  layers().captions = {};
  EXPECT_NE(outline().find("SHOWN: (not described)"), std::string::npos) << outline();
  layers() = {};
  EXPECT_EQ(outline().find("SAID ("), std::string::npos) << outline();
  EXPECT_EQ(outline().find("SHOWN:"), std::string::npos) << outline();
}

TEST_F(LongTimeline, GetsTheOutlineOnlyIfTheLogIsTooLong) {
  const auto prompt = [&] {
    use("list_assets", "{}");
    return to_json(llm.requests.front().front()).at("content").get<std::string>();
  };
  EXPECT_NE(prompt().find("Outline in sections of"), std::string::npos);
  EXPECT_NE(prompt().find("The footage below is an outline"), std::string::npos);
  make(20);
  EXPECT_EQ(prompt().find("Outline in sections of"), std::string::npos);
  EXPECT_EQ(prompt().find("The footage below is an outline"), std::string::npos);
}

TEST_F(LongTimeline, CutsSilencesByRule) {
  json seen = use("cut_silences", "{}");
  EXPECT_EQ(seen.at("cut"), json::parse(R"({"ranges": 300, "removed_ms": 300000})"));
  EXPECT_EQ(editor::duration_ms(result.document), 300'000);
  ASSERT_EQ(result.operations.size(), 1U);
  EXPECT_EQ(result.operations[0].op, "remove_ranges");

  seen = use("cut_silences", R"({"start_ms": 1500, "end_ms": 6000, "keep_ms": 200})");
  EXPECT_EQ(seen.at("cut"), json::parse(R"({"ranges": 3, "removed_ms": 1900})"));
  seen = use("cut_silences", R"({"min_ms": 1001})");
  EXPECT_EQ(seen.at("cut").at("ranges"), 0);
  EXPECT_NE(seen.at("note").get<std::string>().find("no silence of at least 1001 ms"),
            std::string::npos);
  EXPECT_TRUE(result.operations.empty());
  EXPECT_FALSE(use("cut_silences", R"({"start_ms": 5, "end_ms": 5})").at("ok"));
  EXPECT_FALSE(use("cut_silences", R"({"track_id": "no"})").at("ok"));

  make(2400);
  seen = use("cut_silences", "{}");  // more than one remove_ranges takes
  EXPECT_EQ(seen.at("cut").at("ranges"), 1200);
  EXPECT_EQ(result.operations.size(), 3U);
  const auto& clips = *editor::clips_of(editor::main_track(result.document));
  ASSERT_EQ(clips.size(), 1200U);
  for (std::size_t i = 0; i < clips.size(); ++i) {
    ASSERT_EQ(clips[i].source_in_ms, static_cast<editor::Ms>(i) * 2000);
    ASSERT_EQ(clips[i].timeline_start_ms, static_cast<editor::Ms>(i) * 1000);
  }
}

TEST_F(LongTimeline, SplitsAtShotsByRule) {
  *editor::clips_of(editor::main_track(document)) = {
      {.id = "c", .asset_id = context.assets.front().id, .source_out_ms = 10'000}};
  editor::ShotsData shots;
  for (const auto& [start, end] :
       std::vector<std::pair<int, int>>{{0, 2000}, {2000, 2300}, {2300, 7000}, {7000, 60'000}}) {
    shots.items.push_back({start, end});
  }
  layers().shots = {.status = editor::LayerStatus::ready, .data = shots};
  json seen = use("split_at_shots", R"({"clip_id": "c"})");
  EXPECT_EQ(seen.at("cut"), json::parse(R"({"ranges": 2, "removed_ms": 0})"));
  std::vector<editor::Ms> starts;
  for (const editor::Clip& clip : *editor::clips_of(editor::main_track(result.document))) {
    starts.push_back(clip.timeline_start_ms);
  }
  EXPECT_EQ(starts, (std::vector<editor::Ms>{0, 2000, 7000}));
  EXPECT_EQ(editor::clips_of(editor::main_track(result.document))->front().id, "c");
  ASSERT_EQ(result.operations.size(), 2U);
  EXPECT_EQ(result.operations[0].op, "split_clip");

  EXPECT_EQ(use("split_at_shots", R"({"clip_id": "c", "min_ms": 0})").at("cut").at("ranges"), 3);
  seen = use("split_at_shots", R"({"clip_id": "c", "min_ms": 9000})");
  EXPECT_EQ(seen.at("cut").at("ranges"), 0);
  EXPECT_TRUE(seen.contains("note"));
  EXPECT_FALSE(use("split_at_shots", R"({"clip_id": "no"})").at("ok"));

  // Backwards the cuts come in the opposite order: at 3, 7.7 and 8 s.
  editor::Clip& clip = editor::clips_of(editor::main_track(document))->front();
  editor::Retime turned{.duration_ms = 10'000};
  turned.points = std::optional(std::vector<editor::TimePoint>{{.at_ms = 0, .source_ms = 10'000},
                                                               {.at_ms = 10'000, .source_ms = 0}});
  clip.retime = turned;
  EXPECT_EQ(use("split_at_shots", R"({"clip_id": "c", "min_ms": 0})").at("cut").at("ranges"), 3);
  starts.clear();
  for (const editor::Clip& part : *editor::clips_of(editor::main_track(result.document))) {
    starts.push_back(part.timeline_start_ms);
  }
  EXPECT_EQ(starts, (std::vector<editor::Ms>{0, 3000, 7700, 8000}));
  clip.retime = std::optional<editor::Retime>();

  shots.items.clear();
  for (int i = 0; i < 300; ++i) shots.items.push_back({i * 30, (i + 1) * 30});
  layers().shots = {.status = editor::LayerStatus::ready, .data = shots};
  seen = use("split_at_shots", R"({"clip_id": "c", "min_ms": 0})");
  EXPECT_EQ(seen.at("cut").at("ranges"), 200);
  EXPECT_NE(seen.at("note").get<std::string>().find("first 200 of 299"), std::string::npos);

  layers().shots = {};
  EXPECT_TRUE(use("split_at_shots", R"({"clip_id": "c"})").contains("pending"));
}

TEST_F(LongTimeline, CutsFillersByRule) {
  EXPECT_EQ(use("cut_fillers", "{}").at("cut").at("ranges"), 30);
  EXPECT_EQ(use("cut_fillers", R"({"start_ms": 0, "end_ms": 60000})").at("cut").at("ranges"), 3);
  const json none = use("cut_fillers", R"({"except": ["um"]})");
  EXPECT_EQ(none.at("cut").at("ranges"), 0);
  EXPECT_EQ(none.at("note"), "no filler words found in the range");
  layers().transcript.status = editor::LayerStatus::pending;
  layers().transcript.covered_ms = 300'000;
  EXPECT_TRUE(use("cut_fillers", "{}").contains("partly_indexed"));
}

TEST_F(LongTimeline, ShowsLargeProjectsInParts) {
  const auto split_into = [&](int count) {
    auto& clips = *editor::clips_of(editor::main_track(document));
    const editor::Clip first = clips.front();
    clips.clear();
    for (int i = 0; i < count; ++i) {
      editor::Clip clip = first;
      clip.id = "p" + std::to_string(i);
      clip.timeline_start_ms = clip.source_in_ms = i * 100;
      clip.source_out_ms = clip.source_in_ms + 100;
      clips.push_back(clip);
    }
  };
  split_into(60);
  EXPECT_EQ(use("get_project", "{}").at("data").at("clips").size(), 60U);
  split_into(61);
  json project = use("get_project", "{}").at("data");
  EXPECT_FALSE(project.contains("clips"));
  EXPECT_EQ(project.at("tracks").at(0).at("item_count"), 61);
  EXPECT_EQ(project.at("tracks").at(0).at("last_item").at("clip_id"), "p60");
  split_into(130);
  json clips = use("get_clips", R"({"start_ms": 100, "end_ms": 300})").at("data");
  EXPECT_EQ(clips.at("clips").size(), 2U);
  EXPECT_FALSE(clips.contains("truncated_at_ms"));
  clips = use("get_clips", R"({"start_ms": 0, "end_ms": 13000})").at("data");
  EXPECT_EQ(clips.at("clips").size(), 100U);
  EXPECT_EQ(clips.at("truncated_at_ms"), 10'000);
  EXPECT_FALSE(use("get_clips", R"({"track_id": "no", "start_ms": 0, "end_ms": 1})").at("ok"));

  // Shapes count, and are listed only if there are any.
  EXPECT_FALSE(clips.contains("shapes"));
  split_into(60);
  use("add_shape", R"({"shape": "star", "timeline_start_ms": 50, "duration_ms": 100})");
  document = result.document;
  project = use("get_project", "{}").at("data");
  EXPECT_EQ(project.at("tracks").at(1).at("item_count"), 1);
  EXPECT_EQ(project.at("tracks").at(1).at("first_item").at("shape"), "star");
  EXPECT_EQ(project.at("note").get<std::string>().substr(0, 29), "61 clips, texts and shapes. U");
  clips = use("get_clips", R"({"start_ms": 100, "end_ms": 200})").at("data");
  EXPECT_EQ(clips.at("clips").size(), 1U);
  EXPECT_EQ(clips.at("shapes").size(), 1U);
  split_into(130);

  std::string ranges;
  for (int i = 0; i < 40; ++i) {
    ranges += (i ? ", " : "") + std::string("{\"start_ms\": ") + std::to_string(i * 100 + 20) +
              ", \"end_ms\": " + std::to_string(i * 100 + 60) + "}";
  }
  const json cut = use("remove_ranges", "{\"ranges\": [" + ranges + "]}");
  EXPECT_EQ(cut.at("created_ids").size(), 30U);
  EXPECT_EQ(cut.at("more_created"), 10);
}

// --- captions (plan 23 §4.6) ---

/// Words on the main track's only clip, which ends at 5000 ms unless a test says otherwise.
class Captions : public LongTimeline {
 protected:
  using Times = std::vector<std::tuple<editor::Ms, editor::Ms, std::string>>;

  void SetUp() override {
    make(60);
    say(kHello, 5000);
  }
  void say(const Times& words, editor::Ms end, const char* language = "en") {
    auto& clips = *editor::clips_of(editor::main_track(document));
    clips.resize(1);
    clips[0].source_out_ms = end;
    editor::Sentence said{.start_ms = 0, .end_ms = end, .text = "x"};
    for (const auto& [from, to, text] : words) said.words.push_back({from, to, text});
    layers().transcript = {.status = editor::LayerStatus::ready,
                           .data = editor::TranscriptData{language, {said}}};
  }
  const std::vector<editor::TextItem>& captions() const {
    return *editor::items_of(*editor::caption_track(result.document));
  }
  /// "text start-end", and the times of the words after a colon.
  std::vector<std::string> shown() const {
    std::vector<std::string> lines;
    for (const auto& item : captions()) {
      std::string line = item.text + " " + std::to_string(item.timeline_start_ms) + "-" +
                         std::to_string(editor::end_ms(item));
      if (const auto& words = item.words.value()) {
        line += ":";
        for (const auto& [from, to] : *words) {
          line += " " + std::to_string(from) + "-" + std::to_string(to);
        }
      }
      lines.push_back(line);
    }
    return lines;
  }
  using Lines = std::vector<std::string>;

  static inline const Times kHello = {
      {0, 400, " Hello"},  {450, 600, " and"},   {600, 1000, " welcome"}, {1050, 1300, " back"},
      {1350, 1450, " to"}, {1450, 1550, " the"}, {1550, 2000, " show."},  {2900, 3200, " Today"}};
};

TEST_F(Captions, GroupTheWords) {
  const json seen = use("make_captions", R"({"look": "plain", "max_words": 4})");
  EXPECT_EQ(shown(),
            (Lines{"Hello and welcome back 0-1350: 0-400 450-600 600-1000 1050-1300",
                   "to the show. 1350-2300: 0-100 100-200 200-650", "Today 2900-3500: 0-300"}));
  const json& made = seen.at("captions");
  EXPECT_EQ(made.at("count"), 3);
  EXPECT_EQ(made.at("start_ms"), 0);
  EXPECT_EQ(made.at("end_ms"), 3500);
  EXPECT_EQ(made.at("first_texts").size(), 3U);
  EXPECT_FALSE(seen.contains("cut"));
  const auto& style = captions()[0].style.value();
  EXPECT_EQ(editor::raw(style.font_size), 54);  // 5 % of 1080
  EXPECT_EQ(editor::font_name(style), "helvetica_neue");
}

TEST_F(Captions, FollowTheSpeedOfAClipAsLongAsItIsHeard) {
  auto& clip = editor::clips_of(editor::main_track(document))->front();
  clip.retime = std::optional(
      editor::Retime{.speed_percent = editor::SpeedPercent(200), .duration_ms = 2500});
  use("make_captions", R"({"look": "plain", "max_words": 4})");
  EXPECT_EQ(shown(),
            (Lines{"Hello and welcome back 0-675: 0-200 225-300 300-500 525-650",
                   "to the show. 675-1300: 0-50 50-100 100-325", "Today 1450-1900: 0-150"}));
  clip.retime = std::optional(
      editor::Retime{.speed_percent = editor::SpeedPercent(500), .duration_ms = 1000});
  EXPECT_EQ(use("make_captions", "{}").at("captions").at("count"), 0);
  const auto layers_of = [&](const std::string&) -> const editor::FootageLayers& {
    return layers();
  };
  EXPECT_EQ(editor::speech_on(editor::main_track(document), layers_of), editor::Speech::none);
}

TEST_F(Captions, EndWithTheTrackAndHaveAtLeastOneFrame) {
  say({{0, 300, "one."}, {300, 305, "two."}, {305, 900, "three."}}, 1000);
  use("make_captions", "{}");  // 60 fps: 5 ms are less than a frame
  EXPECT_EQ(shown(), (Lines{"one. 0-300: 0-300", "two. three. 300-1000: 0-5 5-600"}));
}

TEST_F(Captions, BreakBeforeTheyGetTooLong) {
  const std::string word(40, 'a');
  say({{0, 100, word}, {100, 200, word}, {200, 300, word}}, 1000);
  use("make_captions", "{}");
  ASSERT_EQ(captions().size(), 2U);  // 81 letters, and 122 would be too many
  EXPECT_EQ(captions()[0].text, word + " " + word);
}

TEST_F(Captions, ChooseTheLookByTheCanvas) {
  use("make_captions", "{}");
  EXPECT_FALSE(editor::has_highlight(captions()[0].style.value()));
  EXPECT_EQ(editor::split_words(captions()[0].text).size(), 4U);
  document.settings = {.width = editor::IntBetween<16, 3840>(1080),
                       .height = editor::IntBetween<16, 3840>(1920)};
  use("make_captions", "{}");
  const auto& style = captions()[0].style.value();
  EXPECT_EQ(editor::highlight_color(style), "#FFD60A");
  EXPECT_EQ(editor::raw(style.font_size), 97);  // 9 % of 1080
  EXPECT_EQ(editor::y_percent(style), -15);
  EXPECT_EQ(editor::split_words(captions()[0].text).size(), 3U);
}

TEST_F(Captions, OfALanguageWithoutSpacesHaveNoWords) {
  say({{0, 300, "你好"}, {300, 600, "世界"}}, 5000, "zh");
  const json seen = use("make_captions", R"({"look": "highlight"})");
  EXPECT_EQ(shown(), Lines{"你好世界 0-900"});
  EXPECT_FALSE(editor::has_highlight(captions()[0].style.value()));
  EXPECT_TRUE(seen.contains("look_note")) << seen;
}

TEST_F(Captions, SayWhenSpeechIsMissing) {
  layers().transcript.status = editor::LayerStatus::running;
  layers().transcript.covered_ms = 2500;
  EXPECT_TRUE(use("make_captions", "{}").contains("partly_indexed"));
  EXPECT_FALSE(captions().empty());
  layers().transcript = {};
  const json nothing = use("make_captions", "{}");
  EXPECT_EQ(nothing.at("captions").at("count"), 0);
  EXPECT_NE(nothing.dump().find("note"), std::string::npos);
  EXPECT_TRUE(result.operations.empty());
}

TEST_F(Captions, StayOutOfWhatTheModelReads) {
  for (const int words : {40, 1200}) {
    Times all;
    for (int i = 0; i < words; ++i) {
      all.emplace_back(i * 100, i * 100 + 100, "sayable" + std::to_string(i));
    }
    say(all, words * 100);
    std::ranges::find(context.assets,
                      editor::clips_of(editor::main_track(document))->front().asset_id,
                      &editor::AssetInfo::id)
        ->duration_ms = 200'000;
    llm = {};
    llm.script = {does("make_captions", "{}"),
                  does("get_project", "{}"),
                  does("get_clips", R"({"start_ms": 0, "end_ms": 9000})"),
                  does("add_text", R"({"text": "T", "timeline_start_ms": 0, "duration_ms": 900})"),
                  does("add_track", R"({"kind": "overlay"})"),
                  does("add_text", R"({"text": "T", "timeline_start_ms": 0, "duration_ms": 900})"),
                  says("Done.")};
    result = editor::run_agent("x", document, context, llm, perception, {.review = false});
    EXPECT_EQ(captions().size(), static_cast<std::size_t>(words / 4));
    json made = answer(llm, 0);
    made.at("captions").erase("first_texts");
    for (const json& seen : {made, answer(llm, 1), answer(llm, 2)}) {
      EXPECT_EQ(seen.dump().find("sayable"), std::string::npos) << words << seen.dump();
      EXPECT_NE(seen.dump().find("c1"), std::string::npos) << words << seen.dump();
    }
    EXPECT_NE(answer(llm, 1).dump().find("\"count\":" + std::to_string(words / 4)),
              std::string::npos);
    // A new text never goes onto the captions.
    EXPECT_EQ(answer(llm, 3).at("error").at("rule"), "no_overlay_track");
    EXPECT_TRUE(answer(llm, 5).at("ok"));
    EXPECT_EQ(captions().size(), static_cast<std::size_t>(words / 4));
  }
}

TEST_F(Captions, AreShortInAPromptToRevise) {
  Times all;
  for (int i = 0; i < 1000; ++i) all.emplace_back(i * 10, i * 10 + 10, "sayable.");
  say(all, 10'000);
  document.settings.fps = editor::IntBetween<24, 240>(240);
  use("make_captions", R"({"max_words": 1})");
  ASSERT_EQ(captions().size(), 1000U);
  rfl::Generic::Array ids;
  for (const auto& item : captions()) ids.emplace_back(item.id);
  std::vector<editor::AppliedOperation> operations = result.operations;
  operations.push_back({.op = "set_text_style", .params = editor::object({{"text_ids", ids}})});
  const std::string prompt = editor::build_revise_prompt(
      {.root_prompt = "x", .feedback = {"y"}, .previous_operations = operations});
  EXPECT_LT(prompt.size(), 20'000U);
  EXPECT_NE(prompt.find("\"count\""), std::string::npos) << prompt;
  EXPECT_NE(prompt.find("1000 texts"), std::string::npos) << prompt;
}

TEST_F(Captions, WithWrongTimesDoNotEndTheRun) {
  const json seen = use("add_captions", R"({"captions": [{"text": "a", "start_ms": 0,
      "duration_ms": 500, "words": [{"start_ms": 400, "end_ms": 600}]}]})");
  EXPECT_EQ(seen.at("error").at("rule"), "words_invalid");
  EXPECT_EQ(result.reply, "Done.");
}

// --- loudness (plan 25 §4.6) ---

/// One clip of 60 s at -20 LUFS, in which something is said.
class LoudnessTools : public LongTimeline {
 protected:
  void SetUp() override {
    make(60);
    layers().loudness = even_loudness(600, -200);
  }
  int volume() const {
    return editor::volume_percent(editor::clips_of(editor::main_track(result.document))->front());
  }
  /// The same clip again, on an audio track.
  void add_track() {
    editor::AudioTrack track;
    track.id = "more";
    std::vector<editor::Clip> clips = *editor::clips_of(editor::main_track(document));
    clips.front().id = "m1";
    track.clips = clips;
    document.tracks.emplace_back(track);
  }
};

TEST_F(LoudnessTools, LevelClipsSetsTheirVolumes) {
  const json seen = use("level_clips", "{}");  // 4 LU more, 10^(4/20)
  EXPECT_EQ(volume(), 158);
  EXPECT_EQ(seen.at("loudness").at("count"), 1);
  EXPECT_FALSE(seen.contains("captions"));
  document = result.document;  // it starts from the file, not from the present volume
  use("level_clips", R"({"clip_ids": ["c1"], "target_lufs": -26})");
  EXPECT_EQ(volume(), 50);
  add_track();
  use("level_clips", R"({"track_id": "more", "target_lufs": -20})");
  EXPECT_EQ(editor::volume_percent(editor::clips_of(result.document.tracks.back())->front()), 100);
}

TEST_F(LoudnessTools, LevelClipsSaysWhatItCannotDo) {
  layers().loudness = even_loudness(600, -350);
  EXPECT_NE(use("level_clips", "{}").dump().find("-23.0 LUFS"), std::string::npos);
  EXPECT_EQ(volume(), 400);  // +12 LU
  layers().loudness = std::nullopt;
  EXPECT_NE(use("level_clips", "{}").dump().find("isn't measured yet: a.mp4"), std::string::npos);
  EXPECT_TRUE(result.operations.empty());
  EXPECT_EQ(use("level_clips", R"({"clip_ids": ["nope"]})").at("error").at("field"), "clip_ids.0");
}

TEST_F(LoudnessTools, SetLoudnessSetsTheVolumeOfTheVideo) {
  const json seen = use("set_loudness", "{}").at("loudness");  // 6 LU more
  EXPECT_EQ(editor::master_volume_percent(result.document), 200);
  EXPECT_EQ(seen.at("volume_percent"), 200);
  EXPECT_EQ(seen.at("before_lufs"), -20);
  EXPECT_FALSE(seen.contains("count"));
  add_track();  // the mix has -17
  use("set_loudness", R"({"target_lufs": -14})");
  EXPECT_EQ(editor::master_volume_percent(result.document), 141);
  document = result.document;
  EXPECT_NE(use("set_loudness", "{}").dump().find("already"), std::string::npos);
  layers().loudness = std::nullopt;
  EXPECT_NE(use("set_loudness", "{}").dump().find("isn't measured yet: a.mp4"), std::string::npos);
  EXPECT_TRUE(result.operations.empty());
}

}  // namespace
