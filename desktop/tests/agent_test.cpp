// The agent against the web app's: its tools, the footage it is shown, what its perception tools
// return, and whole runs with a scripted model. Fixtures: backend/scripts/export_agent_fixtures.py.
#include <gtest/gtest.h>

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
#include "agent/footage_log.hpp"
#include "agent/json_text.hpp"
#include "agent/revise_prompt.hpp"
#include "agent/system_prompt.hpp"
#include "agent/tools.hpp"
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

  editor::LlmResponse complete(const std::vector<editor::Message>& messages,
                               const std::vector<rfl::Generic>& tools, editor::Deadline) override {
    requests.push_back(messages);
    tool_count = tools.size();
    if (script.empty()) throw editor::LlmError("the script is over");
    const auto step = script.front();
    script.pop_front();
    return step();
  }
};

editor::LlmResponse read_response(const ordered_json& data) {
  editor::LlmResponse response;
  if (!data.at("content").is_null()) response.content = data.at("content");
  for (const auto& call : data.at("tool_calls")) {
    response.tool_calls.push_back({call.at("id"), call.at("name"), call.at("arguments")});
  }
  return response;
}

editor::LlmResponse call(const std::string& tool, const std::string& arguments) {
  return {std::nullopt, {{"x", tool, arguments}}};
}

// --- the timeline's footage and the perception tools ---

class AgentView : public testing::TestWithParam<AgentCase> {};

TEST_P(AgentView, MatchesTheWebApp) {
  const ordered_json& data = GetParam().data;
  const auto document = read_document(data);
  FakeFrames frames;
  for (const auto& at : data.at("unavailable")) frames.unavailable.emplace(at.at(0), at.at(1));
  editor::PerceptionContext context{read_footage(data.at("footage")), &frames,
                                    data.at("calls_left")};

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
    EXPECT_EQ(editor::json_text(seen.data), data.at("result").get<std::string>());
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

// --- whole runs ---

const ordered_json& run_fixture() {
  static const auto fixture =
      read_ordered_json(std::filesystem::path(FIXTURES_DIR) / "agent_runs.json");
  return fixture;
}

/// A message with the wording of tool errors removed: only their rule and field are shared.
ordered_json comparable(ordered_json message) {
  if (message.at("role") != "tool") return message;
  auto result = ordered_json::parse(message.at("content").get<std::string>());
  if (result.at("ok") == true) return message;
  result.at("error").erase("message");
  message["content"] = result;
  return message;
}

void expect_operations(const std::vector<editor::AppliedOperation>& actual,
                       const ordered_json& expected) {
  EXPECT_EQ(to_json(rfl::to_generic(actual)), json(expected));
}

class AgentRun : public testing::TestWithParam<AgentCase> {};

TEST_P(AgentRun, MatchesTheWebApp) {
  const ordered_json& data = GetParam().data;
  FakeLlm llm;
  for (const auto& step : data.at("script")) {
    llm.script.push_back([step]() -> editor::LlmResponse {
      if (step.is_null()) throw editor::LlmError("boom");
      return read_response(step);
    });
  }
  FakeFrames frames;
  const bool vision = data.at("vision");
  editor::PerceptionContext perception{read_footage(data.at("footage")), vision ? &frames : nullptr,
                                       6};
  const editor::AgentOptions options{
      .mode = data.at("mode") == "propose" ? editor::AgentMode::propose : editor::AgentMode::apply,
      .max_llm_calls = data.at("max_llm_calls")};
  try {
    const auto result =
        editor::run_agent(data.at("prompt"), read_document(data), make_context(data.at("assets")),
                          llm, perception, options);
    ASSERT_TRUE(data.contains("result")) << "expected " << data.at("failure");
    const auto& expected = data.at("result");
    EXPECT_EQ(result.reply, expected.at("reply").get<std::string>());
    EXPECT_EQ(json::parse(editor::write_document(result.document)), json(expected.at("document")));
    EXPECT_EQ(result.llm_calls, expected.at("llm_calls").get<int>());
    EXPECT_EQ(to_json(rfl::to_generic(result.looked_at)), json(expected.at("looked_at")));
    expect_operations(result.operations, expected.at("operations"));
  } catch (const editor::AgentFailed& error) {
    ASSERT_TRUE(data.contains("failure")) << error.what();
    const auto& expected = data.at("failure");
    EXPECT_EQ(rfl::enum_to_string(error.code), expected.at("code").get<std::string>());
    EXPECT_EQ(error.what(), expected.at("message").get<std::string>());
    const auto& details = expected.at("details");
    expect_operations(error.so_far.operations, details.at("operations"));
    EXPECT_EQ(error.last_message ? json(*error.last_message) : json(),
              json(details.at("last_message")));
  }

  ASSERT_EQ(llm.requests.size(), data.at("requests").size());
  std::vector<editor::Message> before;
  for (std::size_t i = 0; i < llm.requests.size(); ++i) {
    const auto& expected = data.at("requests").at(i);
    const auto& actual = llm.requests[i];
    ASSERT_EQ(actual.size(), expected.size()) << "request " << i;
    for (std::size_t m = 0; m < actual.size(); ++m) {
      const auto message = ordered_json::parse(rfl::json::write(actual[m]));
      if (expected.at(m) == "same") {
        ASSERT_LT(m, before.size());
        EXPECT_EQ(message, ordered_json::parse(rfl::json::write(before[m])));
      } else {
        EXPECT_EQ(comparable(message), comparable(expected.at(m)))
            << "request " << i << ", message " << m;
      }
    }
    before = actual;
  }
}

INSTANTIATE_TEST_SUITE_P(, AgentRun, testing::ValuesIn(cases(run_fixture().at("runs"))),
                         test_name<AgentCase>);

class Revision : public testing::TestWithParam<AgentCase> {};

TEST_P(Revision, MatchesTheWebApp) {
  const auto request =
      rfl::json::read<editor::ReviseRequest>(GetParam().data.at("request").dump()).value();
  EXPECT_EQ(editor::build_revise_prompt(request), GetParam().data.at("prompt").get<std::string>());
}

INSTANTIATE_TEST_SUITE_P(, Revision, testing::ValuesIn(cases(run_fixture().at("revisions"))),
                         test_name<AgentCase>);

// --- what the fixtures can't express ---

struct Agent : testing::Test {
  editor::ProjectDocument document = read_document(run_fixture().at("runs").at(0));
  editor::EditContext context = make_context(run_fixture().at("runs").at(0).at("assets"));
  editor::PerceptionContext perception;
  FakeLlm llm;
};

TEST_F(Agent, OffersTheWebAppsTools) {
  const auto expected = read_json(std::filesystem::path(FIXTURES_DIR) / "agent_tools.json");
  std::map<std::string, json> actual;
  for (const auto& tool : editor::tool_definitions(true)) {
    const json definition = to_json(tool);
    actual[definition.at("function").at("name")] = definition;
  }
  ASSERT_EQ(actual.size(), expected.size());
  for (const json& tool : expected) {
    const json& got = actual[tool.at("function").at("name")];
    EXPECT_EQ(got, tool) << json::diff(tool, got);
  }
  EXPECT_EQ(editor::tool_definitions(false).size(), expected.size() - 1);
}

TEST_F(Agent, LeavesTheGivenDocumentUnchanged) {
  const std::string before = editor::write_document(document);
  llm.script = {[] { return call("delete_clip", R"({"clip_id": "c1"})"); },
                [] { return editor::LlmResponse{"Done.", {}}; }};
  const auto result = editor::run_agent("x", document, context, llm, perception);
  EXPECT_EQ(result.operations.size(), 1u);
  EXPECT_EQ(editor::write_document(document), before);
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

}  // namespace
