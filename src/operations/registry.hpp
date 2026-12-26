// Every operation by name: the single source for the UI, the agent's tools, and dispatch.
#pragma once

#include <string_view>
#include <vector>

#include "operations/operation.hpp"

namespace editor {

/// Every operation and read-only tool. All of them are offered to the agent.
const std::vector<OperationSpec>& operations();

struct OperationResult {
  ProjectDocument document;
  CreatedIds created_ids;
};

/// Validates `params` (a JSON object), applies an edit to a copy of `document`, and checks the
/// document's invariants. Throws OperationError if the edit is rejected.
OperationResult apply_operation(const ProjectDocument& document, std::string_view name,
                                const rfl::Generic& params, const EditContext& context);

/// Runs a read-only tool and returns its data. Throws OperationError if it is rejected.
rfl::Generic run_read_tool(const ProjectDocument& document, std::string_view name,
                           const rfl::Generic& params, const EditContext& context);

}  // namespace editor
