// The tools offered to the model: every operation, read tool, bulk cut and perception tool.
#pragma once

#include <rfl.hpp>
#include <vector>

namespace editor {

/// OpenAI-style tool definitions. Without `vision`, tools that return images are left out.
std::vector<rfl::Generic> tool_definitions(bool vision);

}  // namespace editor
