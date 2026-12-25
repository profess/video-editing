// The system prompt: rules, the project, the media library and the footage log.
#pragma once

#include <string>

#include "agent/agent_loop.hpp"

namespace editor {

std::string system_prompt(const ProjectDocument& document, const EditContext& context,
                          const PerceptionContext& perception, AgentMode mode,
                          const std::string& brief = {});

}  // namespace editor
