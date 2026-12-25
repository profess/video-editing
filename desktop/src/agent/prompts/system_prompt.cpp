#include "agent/prompts/system_prompt.hpp"

#include <array>
#include <string_view>
#include <utility>

#include "agent/json_text.hpp"
#include "agent/prompts/footage_log.hpp"
#include "agent/prompts/library_summary.hpp"
#include "agent/prompts/system_prompt_text.hpp"
#include "document/text.hpp"
#include "document/timeline.hpp"
#include "operations/registry.hpp"

namespace editor {
namespace {

constexpr const char* kSeeingWithFrames =
    "- For anything visual, find the candidate SHOT in the log, then call view_frames on it. "
    "Narrow the range with more view_frames calls until neighbouring frames are at most 500 ms "
    "apart before you cut on a visual event.\n"
    "- view_frames shows the source video only, without the project's text overlays.";
constexpr const char* kSeeingWithoutFrames =
    "- You cannot look at frames. For visual requests, use the SHOT captions; if they are not "
    "specific enough, make your best guess and say exactly what you assumed.";
constexpr const char* kPlanRule =
    "- Begin your reply with a short numbered plan of what you did, then your assumptions.";

}  // namespace

std::string system_prompt(const ProjectDocument& document, const EditContext& context,
                          const PerceptionContext& perception, AgentMode mode,
                          const std::string& brief) {
  const rfl::Generic no_params{rfl::Generic::Object()};
  const auto view = [&](const char* tool) {
    return json_text(run_read_tool(document, tool, no_params, context), JsonStyle::indented);
  };
  const std::array<std::pair<std::string_view, std::string>, 7> values = {{
      {"{seeing}", perception.frames ? kSeeingWithFrames : kSeeingWithoutFrames},
      {"{mode_rules}", mode == AgentMode::propose ? kPlanRule : ""},
      {"{brief}", strip(brief).empty() ? "(none)" : strip(brief)},
      {"{project}", view("get_project")},
      {"{assets}", view("list_assets")},
      {"{library}", library_summary(context.assets, perception.footage)},
      {"{footage}", format_footage_log(map_to_timeline(main_track(document), perception.footage))},
  }};
  // One pass over the template, so text from the project can't be taken for a placeholder.
  std::string out;
  std::string_view rest = kSystemPromptText;
  while (!rest.empty()) {
    const std::size_t brace = rest.find('{');
    out += rest.substr(0, brace);
    if (brace == std::string_view::npos) break;
    rest.remove_prefix(brace);
    std::size_t used = 1;
    std::string_view text = rest.substr(0, 1);
    for (const auto& [name, value] : values) {
      if (rest.starts_with(name)) {
        text = value;
        used = name.size();
      }
    }
    out += text;
    rest.remove_prefix(used);
  }
  return out;
}

}  // namespace editor
