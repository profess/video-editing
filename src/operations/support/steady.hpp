// Masks that move and stabilising exclude each other: the places were found in the original, and
// stabilising moves its picture (plan 29 §4.8a).
#pragma once

#include <string>
#include <vector>

#include "operations/support/common.hpp"

namespace editor {

/// Refuses if a clip that the operation changed is now both stabilised and has a mask that moves.
/// `field` is the param at fault.
void check_steady(const std::string& op, const std::string& field,
                  const std::vector<Target>& clips);

}  // namespace editor
