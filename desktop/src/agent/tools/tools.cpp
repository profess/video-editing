#include "agent/tools/tools.hpp"

#include "agent/tools/perception.hpp"
#include "operations/registry.hpp"

namespace editor {
namespace {

template <class Spec>
rfl::Generic definition(const Spec& spec) {
  rfl::Generic::Object function;
  function["name"] = rfl::Generic(spec.name);
  function["description"] = rfl::Generic(spec.description);
  function["parameters"] = spec.params_schema;
  rfl::Generic::Object tool;
  tool["type"] = rfl::Generic("function");
  tool["function"] = rfl::Generic(function);
  return rfl::Generic(tool);
}

}  // namespace

std::vector<rfl::Generic> tool_definitions(bool vision) {
  std::vector<rfl::Generic> tools;
  for (const OperationSpec& spec : operations()) tools.push_back(definition(spec));
  for (const PerceptionTool& tool : perception_tools()) {
    if (vision || !tool.needs_vision) tools.push_back(definition(tool));
  }
  return tools;
}

}  // namespace editor
