// JSON as text for the model, written byte for byte like Python's `json.dumps`. The prompts and
// tool results the agent was evaluated with were written that way (plans/12 D10(d)).
#pragma once

#include <rfl.hpp>
#include <string>

namespace editor {

enum class JsonStyle {
  spaced,    ///< `json.dumps(value)`
  indented,  ///< `json.dumps(value, indent=1)`
  compact,   ///< `json.dumps(value, separators=(",", ":"), sort_keys=True)`
};

std::string json_text(const rfl::Generic& value, JsonStyle style = JsonStyle::spaced);

}  // namespace editor
