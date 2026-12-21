// Document invariants, checked after every operation as a guard against bugs.
#pragma once

#include <stdexcept>
#include <vector>

#include "document/timeline.hpp"

namespace editor {

/// A document broke an invariant. Always a bug in an operation, never a user error.
struct InvariantViolation : std::logic_error {
  using std::logic_error::logic_error;
};

/// Throws InvariantViolation if the document is not valid.
void validate_document(const ProjectDocument& document, const std::vector<AssetInfo>& assets);

}  // namespace editor
