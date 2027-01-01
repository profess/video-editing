#include "agent/tools/tools.hpp"

#include "agent/tools/perception.hpp"
#include "agent/tools/planned_edits.hpp"
#include "document/generic.hpp"
#include "operations/registry.hpp"

namespace editor {
namespace {

template <class Spec>
rfl::Generic definition(const Spec& spec) {
  return object({{"type", "function"},
                 {"function", object({{"name", spec.name},
                                      {"description", spec.description},
                                      {"parameters", spec.params_schema}})}});
}

}  // namespace

std::vector<rfl::Generic> tool_definitions(bool vision) {
  std::vector<rfl::Generic> tools;
  for (const OperationSpec& spec : operations()) tools.push_back(definition(spec));
  for (const PlannedEditTool& tool : planned_edit_tools()) tools.push_back(definition(tool));
  for (const PerceptionTool& tool : perception_tools()) {
    if (vision || !tool.needs_vision) tools.push_back(definition(tool));
  }
  return tools;
}

}  // namespace editor
