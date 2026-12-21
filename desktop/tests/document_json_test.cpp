// The C++ document against the web app's: fixtures were produced by the Pydantic models.
#include "document/document_json.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <nlohmann/json-schema.hpp>
#include <nlohmann/json.hpp>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using nlohmann::json;
namespace fs = std::filesystem;

const fs::path kFixtures = FIXTURES_DIR;

std::string read_file(const fs::path& path) {
  std::ifstream in(path);
  if (!in) throw std::runtime_error("cannot read " + path.string());
  std::stringstream text;
  text << in.rdbuf();
  return text.str();
}

json read_json(const fs::path& path) { return json::parse(read_file(path)); }

/// A document as the web app stored it, and what the web app loads it as.
struct RoundTrip {
  std::string name;
  json stored;
  json loaded;
};

void PrintTo(const RoundTrip& c, std::ostream* out) { *out << c.name; }

struct Rejected {
  std::string name;
  json document;
};

void PrintTo(const Rejected& c, std::ostream* out) { *out << c.name; }

std::vector<RoundTrip> round_trips() {
  std::vector<RoundTrip> cases;
  for (const auto& entry : fs::directory_iterator(kFixtures / "web_projects")) {
    const json file = read_json(entry.path());
    cases.push_back({entry.path().stem().string(), file.at("stored"), file.at("loaded")});
  }
  const json constructed = read_json(kFixtures / "constructed.json");
  for (const auto& [name, value] : constructed.items()) {
    cases.push_back({name, value.at("stored"), value.at("loaded")});
  }
  std::sort(cases.begin(), cases.end(), [](const auto& a, const auto& b) { return a.name < b.name; });
  return cases;
}

std::vector<Rejected> rejected() {
  std::vector<Rejected> cases;
  const json file = read_json(kFixtures / "rejected.json");
  for (const auto& [name, document] : file.items()) cases.push_back({name, document});
  return cases;
}

/// GoogleTest names allow only letters, digits and underscores.
template <class Case>
std::string test_name(const testing::TestParamInfo<Case>& info) {
  std::string name = info.param.name;
  for (char& c : name) {
    if (!std::isalnum(static_cast<unsigned char>(c))) c = '_';
  }
  return name;
}

std::string rewrite(const std::string& text) {
  const auto document = editor::parse_document(text);
  if (!document) throw std::runtime_error(document.error().what());
  return editor::write_document(*document);
}

class DocumentRoundTrip : public testing::TestWithParam<RoundTrip> {};

TEST_P(DocumentRoundTrip, LoadsAndWritesLikeTheWebApp) {
  const std::string written = rewrite(GetParam().stored.dump());
  EXPECT_EQ(json::parse(written), GetParam().loaded);
  EXPECT_EQ(rewrite(written), written) << "a written document must come back unchanged";
}

TEST_P(DocumentRoundTrip, WritesWhatThePydanticSchemaAccepts) {
  nlohmann::json_schema::json_validator validator;
  validator.set_root_schema(read_json(kFixtures / "pydantic-document.schema.json"));
  EXPECT_NO_THROW(validator.validate(json::parse(rewrite(GetParam().stored.dump()))));
}

INSTANTIATE_TEST_SUITE_P(Fixtures, DocumentRoundTrip, testing::ValuesIn(round_trips()),
                         test_name<RoundTrip>);

class DocumentRejection : public testing::TestWithParam<Rejected> {};

TEST_P(DocumentRejection, IsRejected) {
  EXPECT_FALSE(editor::parse_document(GetParam().document.dump()));
}

INSTANTIATE_TEST_SUITE_P(Fixtures, DocumentRejection, testing::ValuesIn(rejected()),
                         test_name<Rejected>);

TEST(DocumentJson, MalformedJsonIsRejected) {
  for (const char* text : {"", "{", "{} trailing", "\xff"}) {
    EXPECT_FALSE(editor::parse_document(text)) << text;
  }
}

TEST(DocumentSchema, MatchesTheCommittedSnapshot) {
  const fs::path path = fs::path(SCHEMAS_DIR) / "document.schema.json";
  if (std::getenv("UPDATE_SNAPSHOTS") != nullptr) {
    std::ofstream(path) << editor::document_schema();
    GTEST_SKIP() << "wrote " << path;
  }
  EXPECT_EQ(editor::document_schema(), read_file(path))
      << "The document format changed. If that is intended, rerun with UPDATE_SNAPSHOTS=1.";
}

}  // namespace
