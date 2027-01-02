// The operation cases (cases/operations/*.json). Format: cases/AGENTS.md.
#include <gtest/gtest.h>

#include <algorithm>
#include <nlohmann/json.hpp>
#include <string>
#include <vector>

#include "document/notation.hpp"
#include "support.hpp"

namespace {

using nlohmann::json;
namespace fs = std::filesystem;

struct OperationCase {
  std::string name;
  json data;
};

void PrintTo(const OperationCase& c, std::ostream* out) { *out << c.name; }

/// OPERATION_CASES_DIR runs another folder of cases in the same format.
std::vector<OperationCase> load_cases() {
  const char* other = std::getenv("OPERATION_CASES_DIR");
  std::vector<OperationCase> cases;
  for (const auto& entry : fs::directory_iterator(other ? other : CASES_DIR)) {
    if (entry.path().extension() != ".json") continue;
    const json file = read_json(entry.path());
    for (const json& data : file.at("cases")) {
      cases.push_back(
          {entry.path().stem().string() + " " + data.at("id").get<std::string>(), data});
    }
  }
  std::sort(cases.begin(), cases.end(),
            [](const auto& a, const auto& b) { return a.name < b.name; });
  return cases;
}

std::string layout(const editor::ProjectDocument& document) {
  std::string out;
  for (const auto& track : document.tracks) {
    if (!out.empty()) out += " ";
    out +=
        editor::track_id(track) + ":" + editor::track_kind(track) + ":" + editor::track_name(track);
  }
  return out;
}

/// A text or shape as it is saved, or null.
json stored_text(const editor::ProjectDocument& document, const std::string& id) {
  const json saved = json::parse(editor::write_document(document));
  for (const json& track : saved.at("tracks")) {
    for (const char* list : {"items", "shapes"}) {
      for (const json& item : track.value(list, json::array())) {
        if (item.at("id") == id) return item;
      }
    }
  }
  return {};
}

class SharedOperationCase : public testing::TestWithParam<OperationCase> {};

TEST_P(SharedOperationCase, MatchesTheWebApp) {
  const json& data = GetParam().data;
  ASSERT_NE(data.contains("expect"), data.contains("reject"));
  editor::ProjectDocument document = parse(data.at("document"));
  editor::EditContext context = make_context(data.at("assets"));
  context.can_smooth_motion = data.value("can_smooth_motion", false);
  std::vector<std::string> created;

  for (std::size_t i = 0; i < data.at("operations").size(); ++i) {
    const json& operation = data.at("operations")[i];
    const std::string name = operation.at("name");
    try {
      auto result =
          editor::apply_operation(document, name, generic(operation.at("params")), context);
      document = std::move(result.document);
      created.insert(created.end(), result.created_ids.begin(), result.created_ids.end());
    } catch (const editor::OperationError& error) {
      const json got = {{"op_index", i},
                        {"rule", error.rule},
                        {"field", error.field ? json(*error.field) : json(nullptr)}};
      ASSERT_TRUE(data.contains("reject"))
          << "unexpected rejection " << got << ": " << error.what();
      EXPECT_EQ(got, data.at("reject")) << error.what();
      EXPECT_EQ(error.op, name);
      return;
    }
  }
  ASSERT_FALSE(data.contains("reject")) << "expected a rejection, but every operation succeeded";

  const json& expect = data.at("expect");
  const std::string timeline = "\nfull timeline:\n" + editor::format_timeline(document);
  const json tracks = expect.value("tracks", json::object());
  for (const auto& [id, notation] : tracks.items()) {
    const editor::Track* track = editor::find_track(document, id);
    ASSERT_NE(track, nullptr) << "no track " << id << timeline;
    EXPECT_EQ(editor::format_track(*track), notation.get<std::string>()) << timeline;
  }
  if (expect.contains("layout")) {
    EXPECT_EQ(layout(document), expect.at("layout").get<std::string>());
  }
  EXPECT_EQ(json(created), expect.at("created_ids"));
  const json texts = expect.value("texts", json::object());
  for (const auto& [id, fields] : texts.items()) {
    const json text = stored_text(document, id);
    for (const auto& [path, value] : fields.items()) {
      std::string pointer = "/" + path;
      std::ranges::replace(pointer, '.', '/');
      const json::json_pointer at(pointer);
      EXPECT_EQ(text.contains(at) ? text.at(at) : json(), value) << id << " " << path << timeline;
    }
  }
  if (expect.contains("properties")) {
    const json project =
        to_json(editor::run_read_tool(document, "get_project", generic(json::object()), context));
    json shown = json::object();
    for (const json& clip : project.at("clips")) {
      if (clip.contains("properties")) shown[clip.at("clip_id")] = clip.at("properties");
    }
    for (const json& text : project.at("texts")) {
      if (text.contains("properties")) shown[text.at("text_id")] = text.at("properties");
    }
    for (const json& shape : project.value("shapes", json::array())) {
      if (shape.contains("properties")) shown[shape.at("shape_id")] = shape.at("properties");
    }
    for (const auto& [id, properties] : expect.at("properties").items()) {
      EXPECT_EQ(shown.contains(id) ? shown[id] : json::object(), properties) << id << timeline;
    }
  }
}

INSTANTIATE_TEST_SUITE_P(Cases, SharedOperationCase, testing::ValuesIn(load_cases()),
                         test_name<OperationCase>);

}  // namespace
