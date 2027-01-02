// What an operation is: a pure edit of the document, chosen by name, with validated params.
#pragma once

#include <functional>
#include <optional>
#include <rfl.hpp>
#include <stdexcept>
#include <string>
#include <vector>

#include "document/document.hpp"
#include "document/timeline.hpp"

namespace editor {

enum class Actor { user, agent };

/// Everything an operation may need beyond the document. Pure data plus an id source.
struct EditContext {
  std::vector<AssetInfo> assets;
  /// The only source of new ids, so a caller can replay an edit with the same ids.
  std::function<std::string()> new_id;
  Actor actor = Actor::user;
  /// Whether this Mac can make pictures in between for slow motion (plan 29). Only asked when
  /// that is switched on.
  bool can_smooth_motion = false;
};

/// An operation rejected its input. `rule` is a stable snake_case code shared with the web
/// app: it is part of the agent's prompt contract (plans/12 D10(d)).
struct OperationError : std::runtime_error {
  OperationError(std::string op, std::string rule, const std::string& message,
                 std::optional<std::string> field = std::nullopt)
      : std::runtime_error(message),
        op(std::move(op)),
        rule(std::move(rule)),
        field(std::move(field)) {}

  std::string op;
  std::string rule;
  /// Dotted path of the param at fault, e.g. `ranges.0.start_ms`.
  std::optional<std::string> field;
};

/// Ids an operation created, in the order it asked for them.
using CreatedIds = std::vector<std::string>;

struct OperationSpec {
  std::string name;
  /// The tool description the agent reads.
  std::string description;
  /// JSON Schema of the params: the agent's tool parameters, and what params are checked against.
  rfl::Generic params_schema;
  /// Edits the document in place. Empty for a read-only tool.
  std::function<CreatedIds(ProjectDocument&, const rfl::Generic&, const EditContext&)> edit;
  /// Returns data as JSON. Empty for an edit.
  std::function<rfl::Generic(const ProjectDocument&, const rfl::Generic&, const EditContext&)> read;
};

}  // namespace editor
