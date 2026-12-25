// Several operations as one edit: all of them, or none (plan 13 §4.2).
#pragma once

#include <initializer_list>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "operations/operation.hpp"

namespace editor {

/// An operation that someone wants done. The params are not checked yet.
struct OperationRequest {
  std::string op;
  rfl::Generic params;
};

/// An operation that has been done.
struct AppliedOperation {
  std::string op;
  /// The params as used: values converted and defaults filled in.
  rfl::Generic params;
  std::vector<std::string> created_ids;
};

struct GroupResult {
  ProjectDocument document;
  std::vector<AppliedOperation> operations;
};

/// A recorded operation asked for more or fewer ids than it recorded.
struct ReplayMismatch : std::runtime_error {
  using std::runtime_error::runtime_error;
};

using Fields = std::initializer_list<std::pair<std::string, rfl::Generic>>;

/// A JSON object, for params that hold one.
rfl::Generic object(Fields fields);

/// Builds a request: `request("delete_clip", {{"clip_id", id}, {"ripple", true}})`.
OperationRequest request(std::string op, Fields params);

/// Applies one operation and records it.
GroupResult apply_one(const ProjectDocument& document, const OperationRequest& request,
                      const EditContext& context);

/// All or nothing. Throws OperationError.
GroupResult apply_group(const ProjectDocument& document,
                        const std::vector<OperationRequest>& requests, const EditContext& context);

/// Applies recorded operations with their recorded ids, because later ones refer to items that
/// earlier ones created. Throws OperationError or ReplayMismatch.
GroupResult replay_group(const ProjectDocument& document,
                         const std::vector<AppliedOperation>& recorded,
                         const std::vector<AssetInfo>& assets, Actor actor);

}  // namespace editor
