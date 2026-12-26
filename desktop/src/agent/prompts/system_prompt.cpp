#include "agent/prompts/system_prompt.hpp"

#include <array>
#include <string_view>
#include <utility>

#include "agent/json_text.hpp"
#include "agent/project_view.hpp"
#include "agent/prompts/footage_log.hpp"
#include "agent/prompts/library_summary.hpp"
#include "agent/prompts/outline.hpp"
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
/// Added if the timeline's footage is only an outline.
constexpr const char* kOutlineRule =
    "\n- The footage below is an outline: it has no single SHOT, SAID or SILENCE lines. Find what "
    "you need with search_footage, which searches everything that is said and shown and gives "
    "whole sentences and shots with their place on the timeline (on_timeline). Use these where a "
    "rule above speaks of lines in the log."
    "\n- A section of the outline is a fixed length of time, not a scene: SHOWN is only one of its "
    "shots, with the time of that shot. Never cut a whole section because of what it says. For "
    "something that is shown, search for its shots first: the ones next to it may show it too. If "
    "view_frames is available, look at frames of that shot too, to find "
    "where in it the thing begins and ends."
    "\n- \"The part about ...\" is everything from where the speaker turns to that topic until the "
    "speaker turns to the next one, usually minutes. A sentence that a search finds is only one "
    "place in it, often the beginning. Compare the sections of the outline to see how far the "
    "topic goes. Speakers often begin each part with the same words, so search for the words that "
    "began this one to find where the next one begins.";
constexpr const char* kPlanRule =
    "- Begin your reply with a short numbered plan of what you did, then your assumptions.";

}  // namespace

std::string system_prompt(const ProjectDocument& document, const EditContext& context,
                          const PerceptionContext& perception, AgentMode mode,
                          const std::string& brief) {
  const rfl::Generic assets =
      run_read_tool(document, "list_assets", rfl::Generic(rfl::Generic::Object()), context);
  const TimelineFootage footage = map_to_timeline(main_track(document), perception.footage);
  std::string log = format_footage_log(footage, std::string::npos / 2);
  const bool fits = character_count(log) <= kFootageLogBudget;
  if (!fits) log = footage_outline(footage, duration_ms(document));
  const std::array<std::pair<std::string_view, std::string>, 7> values = {{
      {"{seeing}", std::string(perception.frames ? kSeeingWithFrames : kSeeingWithoutFrames) +
                       (fits ? "" : kOutlineRule)},
      {"{mode_rules}", mode == AgentMode::propose ? kPlanRule : ""},
      {"{brief}", strip(brief).empty() ? "(none)" : strip(brief)},
      {"{project}", json_text(project_view(document), JsonStyle::indented)},
      {"{assets}", json_text(assets, JsonStyle::indented)},
      {"{library}", library_summary(context.assets, perception.footage)},
      {"{footage}", std::move(log)},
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
