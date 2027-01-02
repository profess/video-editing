// Which folder of src/ may include which. A new dependency belongs here only after a decision.
#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <map>
#include <regex>
#include <set>
#include <string>

namespace {

namespace fs = std::filesystem;
using Folders = std::set<std::string>;

const std::map<std::string, Folders> kMayInclude = {
    {"document", {}},
    {"footage", {"document"}},
    {"model", {"document"}},
    {"operations", {"document"}},
    {"playback", {"document"}},
    {"media", {"document", "footage"}},
    {"timeline", {"document", "operations", "playback"}},
    {"agent", {"document", "footage", "model", "operations"}},
    {"project", {"document", "footage", "media", "operations"}},
    {"analysis", {"document", "footage", "media", "model"}},
    {"processing", {"document", "media"}},
    {"engine", {"document", "media", "playback"}},
    {"export", {"document", "engine", "media", "playback"}},
    {"cli",
     {"agent", "analysis", "document", "footage", "media", "model", "operations", "processing"}},
    {"app",
     {"agent", "analysis", "document", "engine", "export", "media", "model", "operations",
      "processing", "project", "timeline"}},
};

TEST(Layers, IncludeOnlyWhatTheyMay) {
  const std::regex include("^#include \"([a-z]+)/");
  for (const auto& entry : fs::recursive_directory_iterator(SOURCE_DIR)) {
    const std::string kind = entry.path().extension();
    if (kind != ".cpp" && kind != ".hpp" && kind != ".mm") continue;
    const std::string file = entry.path().lexically_relative(SOURCE_DIR);
    const std::string folder = file.substr(0, file.find('/'));
    ASSERT_TRUE(kMayInclude.contains(folder)) << "add " << folder << " to the table";
    std::ifstream lines(entry.path());
    for (std::string line; std::getline(lines, line);) {
      std::smatch found;
      if (!std::regex_search(line, found, include) || found[1] == folder) continue;
      EXPECT_TRUE(kMayInclude.at(folder).contains(found[1])) << file << ": " << line;
    }
  }
}

}  // namespace
