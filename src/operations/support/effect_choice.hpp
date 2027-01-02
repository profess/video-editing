// Which effect of a clip a param means, and effects that were made for searched places.
#pragma once

#include <cstddef>
#include <optional>
#include <string>

#include "document/document.hpp"

namespace editor {

/// The place in the clip's list of the effect of this type. `index` is the one that was given,
/// from 0. Throws `effect_not_found` or `effect_ambiguous`.
std::size_t find_effect(const std::string& op, const Clip& clip, const std::string& type,
                        const std::optional<int>& index);

}  // namespace editor
