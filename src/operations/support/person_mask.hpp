// Persons can be cut out of videos only (plan 31 §4.2).
#pragma once

#include <string>

#include "operations/operation.hpp"

namespace editor {

/// Throws `property_not_applicable` if the clip shows a photo and has a mask with a person, also if
/// that is the mask of an effect that is switched off.
void check_person(const std::string& op, const std::string& field, const Clip& clip,
                  const EditContext& context);

}  // namespace editor
