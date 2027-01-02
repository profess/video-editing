// Builds a `PlannedEditTool`. Included only by the modules that define one, because it is slow to
// compile.
#pragma once

#include <string>
#include <utility>

#include "agent/tools/perception_common.hpp"
#include "agent/tools/planned_edits.hpp"

namespace editor {

/// `plan(const ProjectDocument&, const Params&, const FootageIndexes&) -> PlannedEdit`. A plan that
/// needs to know the files themselves takes their `std::vector<AssetInfo>` too.
template <class Params, class Plan>
PlannedEditTool planned_tool(std::string name, std::string description, Plan plan) {
  rfl::Generic schema = flat_schema(rfl::json::to_schema<Params>());
  auto checked = [name, schema, plan](const ProjectDocument& document,
                                      const rfl::Generic& arguments, const FootageIndexes& indexes,
                                      const std::vector<AssetInfo>& assets) {
    const Params params = read_params<Params>(name, schema, arguments);
    if constexpr (requires { plan(document, params, indexes, assets); }) {
      return plan(document, params, indexes, assets);
    } else {
      return plan(document, params, indexes);
    }
  };
  return {std::move(name), std::move(description), std::move(schema), std::move(checked)};
}

}  // namespace editor
